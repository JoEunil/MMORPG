module;

#include <cstdint>
#include <mysqlconn/include/mysql/jdbc.h>

#include <cstddef>
#include <cstring>

export module MainServer.IntegrationTestBazaar;
import <memory>;
import <iostream>;
import <format>;
import <thread>;
import <mutex>;
import <condition_variable>;
import <queue>;
import <atomic>;
import <vector>;
import <stdexcept>;
import <chrono>;
import <string>;
import <utility>;
import Cache.Initializer;
import External.CachedClock;
import Core.Cache.Message;
import Core.Cache.Message.Types;
import Core.Cache.Message.Pool;
import Core.Cache.Message.Writer;
import Core.Interface.IItemData;
import Cache.Config;
import Cache.TestSupport;
import Cache.DB.Config;
import Base.Queue.BackPressurePolicy;
import Core.Interface.IMessage;
import Core.Interface.IMessagePool;
import Core.Interface.IMessageQueue;
import Core.Packet.Config;

// ================================================================
// 크래시 테스트 — Debug 빌드, 환경변수로 제어 (Cache::CrashPointForTest)
//
// 1단계 (크래시 유발):
//   set CRASH_POINT=DELIVER   → 배송(DeliverItem) 반영 후 flush 전 abort
//   set CRASH_POINT=CLAIM     → 인벤토리 flush 후 outbox CLAIM 전 abort
// 2단계 (복구 검증, cleanup 없이 재실행):
//   set CRASH_VERIFY=1        → CheckOutbox 재시도 후 exactly-once 확인
// ================================================================

namespace Test {
    inline Core::CoreMessagePool& g_msgPool() {
        static Core::CoreMessagePool pool;
        return pool;
    }
    struct CacheNode;
    static void WarmUp(CacheNode& node, uint64_t charID, uint64_t sessionID);
    using ScopedMessage = Core::CoreMessagePool::ScopedMessage;
    // ----------------------------------------------------------------
    // MockMessageQueue
    // ----------------------------------------------------------------
    class MockMessageQueue : public Core::IMessageQueue {
    public:
        Base::EnqueueResult EnqueueMessage(const Core::IMessage* msg) override {
            auto copy = g_msgPool().AcquireScoped();
            if (copy == nullptr)
                return Base::EnqueueResult::Rejected;
            std::memcpy(copy->GetBuffer(), msg->GetBuffer(), msg->GetLength());
            copy->SetLength(msg->GetLength());
            std::lock_guard lock(m_mutex);
            m_received.push(std::move(copy));
            m_cv.notify_one();
            return Base::EnqueueResult::Queued;
        }
        ScopedMessage WaitFor(int ms = 5000) {
            std::unique_lock lock(m_mutex);
            if (m_cv.wait_for(lock, std::chrono::milliseconds(ms),
                [this] { return !m_received.empty(); })) {
                auto msg = std::move(m_received.front());
                m_received.pop();
                return msg;
            }
            return nullptr;
        }

    private:
        std::mutex                 m_mutex;
        std::condition_variable    m_cv;
        std::queue<ScopedMessage> m_received;
    };

    // ----------------------------------------------------------------
    // 상수
    // DB에 캐릭터 11~5010 미리 생성, currency/diamond 할당됨
    // ----------------------------------------------------------------
    inline constexpr int      MSG_LEN = 512;
    inline constexpr uint64_t SESSION_A = 1004; // seller
    inline constexpr uint64_t SESSION_B = 1005; // buyer1
    inline constexpr uint64_t SESSION_C = 1006; // buyer2
    inline constexpr uint64_t CHAR_A = 50;   // seller
    inline constexpr uint64_t CHAR_B = 51;   // buyer1
    inline constexpr uint64_t CHAR_C = 52;   // buyer2
    inline constexpr uint64_t CHAR_LOAD_BASE = 60;   // 부하테스트 buyer 시작 ID (20~29)

    // ----------------------------------------------------------------
    // 헬퍼
    // ----------------------------------------------------------------
    template<typename BodyType>
    static ScopedMessage MakeMsg(uint16_t msgType, uint64_t sessionID, const BodyType& body) {
		auto msg = g_msgPool().AcquireScoped();
        if (!msg)
            throw std::runtime_error("Bazaar test message pool exhausted");
        auto* st = reinterpret_cast<Core::MsgStruct<BodyType>*>(msg->GetBuffer());
        st->header.messageType = msgType;
        st->header.sessionID = sessionID;
        st->body = body;
        msg->SetLength(sizeof(Core::MsgStruct<BodyType>));
        return msg;
    }

    template<typename ResBody>
    static const ResBody* GetBody(const ScopedMessage& msg) {
        if (!(msg != nullptr))
            throw std::runtime_error("Missing bazaar response");
        if (!(msg->GetLength() >= sizeof(Core::MsgStruct<ResBody>)))
            throw std::runtime_error("Bazaar response too short");
        return &reinterpret_cast<Core::MsgStruct<ResBody>*>(msg->GetBuffer())->body;
    }

    // Cache::Initializer + MockMessageQueue 묶음
    struct CacheNode {
        External::CachedClock clock;
        MockMessageQueue   mq;
        Core::MessagePool<Cache::MSGPOOL_SIZE, Cache::MESSAGE_LEN> messagePool;
        Core::MessageWriter responseWriter;
        Cache::Initializer cache;

        explicit CacheNode(const Core::IItemData& items, const std::string& nodeName = "single")
            : cache(clock, messagePool, responseWriter, items, nullptr, Cache::DEFAULT_WAL_FSYNC_INTERVAL, "wal/bazaar-test/" + nodeName + "/redo") {
            cache.InjectDependencies(&mq);
            cache.Start();
        }
        ~CacheNode() {
        }
        void Send(const ScopedMessage& msg) {
            cache.GetMessageQueue()->EnqueueMessage(msg.get());
        }
        ScopedMessage Wait(int ms = 5000) {
            return mq.WaitFor(ms);
        }
    };

    static uint8_t WaitForAddedInventorySlot(CacheNode& node) {
        auto response = node.Wait();
        if (response == nullptr)
            throw std::runtime_error("Inventory add response timed out before bazaar registration");
        if (response->GetLength() < sizeof(Core::MsgStruct<Core::MsgInventoryUpdateResBody>)) {
            response.reset();
            throw std::runtime_error("Inventory add response was too short for bazaar registration");
        }
        auto* body = GetBody<Core::MsgInventoryUpdateResBody>(response);
        const bool added = body->resStatus == 1 && body->slot < Core::MAX_INVENTORY_ITEMS;
        const auto slot = static_cast<uint8_t>(body->slot);
        response.reset();
        if (!added)
            throw std::runtime_error("Inventory add did not return a valid slot for bazaar registration");
        return slot;
    }

    // outbox 배송 요청 + 결과 반환
    static Core::MsgBazaarCheckOutboxResBody SendCheckOutbox(CacheNode& node, uint64_t charID, uint64_t sessionID) {
        Core::MsgBazaarCheckOutboxBody body{};
        body.characterID = charID;
        auto msg = MakeMsg(Core::MSG_BAZAAR_CHECK_OUTBOX, sessionID, body);
        node.Send(msg);
        msg.reset();
        Core::MsgBazaarCheckOutboxResBody out{};
        auto res = node.Wait();
        if (res) {
            out = *GetBody<Core::MsgBazaarCheckOutboxResBody>(res);
            res.reset();
        }
        return out;
    }

    // 인벤토리 조회 + 출력, itemCount 반환
    static uint16_t PrintInventory(CacheNode& node, uint64_t charID, uint64_t sessionID) {
        Core::MsgInventoryReqBody reqBody{};
        reqBody.characterID = charID;
        auto msg = MakeMsg(Core::MSG_INVENTORY_REQ, sessionID, reqBody);
        node.Send(msg);
        msg.reset();
        auto res = node.Wait();
        if (!res) {
            std::cout << "  인벤토리 조회 타임아웃\n";
            return 0;
        }
        auto* invRes = GetBody<Core::MsgInventoryResBody>(res);
        std::cout << std::format("  인벤토리: status={} count={}\n", invRes->resStatus, invRes->itemCount);
        for (int i = 0; i < invRes->itemCount; ++i)
            std::cout << std::format("    slot={} itemID={} qty={}\n",
                invRes->items[i].slot, invRes->items[i].itemID, invRes->items[i].quantity);
        uint16_t count = invRes->itemCount;
        res.reset();
        return count;
    }

    // ----------------------------------------------------------------
    // DB 상태 체크
    // ----------------------------------------------------------------
    struct DBChecker {
        sql::Connection* conn = nullptr;

        DBChecker() {
            auto* driver = sql::mysql::get_mysql_driver_instance();
            conn = driver->connect(
                Cache::DB_HOST_BAZAAR,
                Cache::DB_USER_BAZAAR,
                Cache::DB_PASS_BAZAAR);
            conn->setSchema(Cache::DB_DB_BAZAAR);
        }
        ~DBChecker() { delete conn; }

        void PrintListing(uint64_t listingID) {
            std::unique_ptr<sql::PreparedStatement> ps(conn->prepareStatement(
                "SELECT listing_id, item_id, quantity, status, buyer_id FROM bazaar WHERE listing_id = ?"));
            ps->setUInt64(1, listingID);
            std::unique_ptr<sql::ResultSet> rs(ps->executeQuery());
            if (rs->next())
                std::cout << std::format("  [bazaar] listing={} item={} qty={} status={} buyer={}\n",
                    rs->getUInt64("listing_id"), rs->getUInt64("item_id"),
                    rs->getUInt("quantity"), rs->getString("status").c_str(),
                    rs->getUInt64("buyer_id"));
            else
                std::cout << std::format("  [bazaar] listing={} 없음\n", listingID);
        }

        void PrintDiamond(uint64_t charID) {
            std::unique_ptr<sql::PreparedStatement> ps(conn->prepareStatement(
                "SELECT char_id, diamond FROM characters_diamond WHERE char_id = ?"));
            ps->setUInt64(1, charID);
            std::unique_ptr<sql::ResultSet> rs(ps->executeQuery());
            if (rs->next())
                std::cout << std::format("  [diamond] char={}  diamond={}\n",
                    charID,  rs->getUInt64("diamond"));
            else
                std::cout << std::format("  [diamond] char={} 없음\n", charID);
        }

        void PrintOutbox(uint64_t charID) {
            std::unique_ptr<sql::PreparedStatement> ps(conn->prepareStatement(
                "SELECT event_id, item_id, quantity, delivery_status FROM buyer_outbox WHERE char_id = ? ORDER BY event_id"));
            ps->setUInt64(1, charID);
            std::unique_ptr<sql::ResultSet> rs(ps->executeQuery());
            bool any = false;
            while (rs->next()) {
                any = true;
                std::cout << std::format("  [outbox] event={} item={} qty={} status={}\n",
                    rs->getUInt64("event_id"), rs->getUInt64("item_id"),
                    rs->getUInt("quantity"), rs->getString("delivery_status").c_str());
            }
            if (!any)
                std::cout << std::format("  [outbox] char={} 기록 없음\n", charID);
        }

        void PrintBazaarLog(uint64_t listingID) {
            std::unique_ptr<sql::PreparedStatement> ps(conn->prepareStatement(
                "SELECT log_id, seller_id, buyer_id, item_type, price FROM bazaar_log WHERE listing_id = ?"));
            ps->setUInt64(1, listingID);
            std::unique_ptr<sql::ResultSet> rs(ps->executeQuery());
            if (rs->next())
                std::cout << std::format("  [bazaar_log] log={} seller={} buyer={} item_type={} price={}\n",
                    rs->getUInt64("log_id"), rs->getUInt64("seller_id"),
                    rs->getUInt64("buyer_id"), rs->getUInt("item_type"), rs->getUInt64("price"));
            else
                std::cout << std::format("  [bazaar_log] listing={} 기록 없음\n", listingID);
        }

        uint64_t FetchLatestListingID(uint64_t charID) {
            auto s = std::unique_ptr<sql::PreparedStatement>(conn->prepareStatement(
                "SELECT listing_id FROM bazaar "
                "WHERE seller_id = ? ORDER BY listing_id DESC LIMIT 1"));
            s->setUInt64(1, charID);
            auto res = std::unique_ptr<sql::ResultSet>(s->executeQuery());
            if (res && res->next()) return res->getUInt64("listing_id");
            return 0;
        }

        uint64_t QuerySingle(const char* like) {
            std::unique_ptr<sql::Statement> st(conn->createStatement());
            std::unique_ptr<sql::ResultSet> rs(st->executeQuery(
                std::format("SHOW GLOBAL STATUS LIKE '{}'", like)));
            if (rs->next()) return std::stoull(rs->getString("Value").c_str());
            return 0;
        }

        struct StatusSnapshot {
            uint64_t commit = 0;
            uint64_t rollback = 0;
            uint64_t lockWaits = 0;
        };
        StatusSnapshot Snapshot() {
            auto query = [&](const char* like) -> uint64_t {
                std::unique_ptr<sql::Statement> st(conn->createStatement());
                std::unique_ptr<sql::ResultSet> rs(st->executeQuery(
                    std::format("SHOW GLOBAL STATUS LIKE '{}'", like)));
                if (rs->next()) return std::stoull(rs->getString("Value").c_str());
                return 0;
                };
            return StatusSnapshot{.commit = query("Com_commit"), .rollback = query("Com_rollback"), .lockWaits = query("Innodb_row_lock_waits")};
        }
        void PrintDiff(const StatusSnapshot& before, const StatusSnapshot& after) {
            std::cout << std::format("  [DB stat] commit+={} rollback+={} lock_waits+={}\n",
                after.commit - before.commit,
                after.rollback - before.rollback,
                after.lockWaits - before.lockWaits);
        }

        void CleanupBazaar() {
            // 테스트 캐릭 범위: CHAR_A~C(50~52), 부하테스트(60~) — 잔여 READY outbox가 남으면
            // 다음 실행의 CheckOutbox에서 재배송돼 테스트가 오염되므로 outbox도 함께 정리
            std::unique_ptr<sql::Statement> st(conn->createStatement());
            st->execute("DELETE FROM bazaar_log WHERE seller_id BETWEEN 50 AND 110 OR buyer_id BETWEEN 50 AND 110");
            st->execute("DELETE FROM buyer_outbox WHERE char_id BETWEEN 50 AND 110");
            st->execute("DELETE FROM bazaar WHERE seller_id BETWEEN 50 AND 110");
        }
    };

    // ================================================================
    // 테스트 케이스
    // ================================================================

    // ----------------------------------------------------------------
    // 1. 인벤토리 아이템 추가/제거
    // ----------------------------------------------------------------
    inline void Test1_Inventory(const Core::IItemData& items) {
        std::cout << "\n=== [1] 인벤토리 추가/제거 ===\n";
        CacheNode node(items);
        WarmUp(node, CHAR_A, SESSION_A);


        // 추가 (HP포션 5개)
        Core::MsgInventoryUpdateBody addBody{};
        addBody.characterID = CHAR_A;
        addBody.itemID = 1;
        addBody.op = 1;
        addBody.change = 5;
        auto msg = MakeMsg(Core::MSG_INVENTORY_UPDATE, SESSION_A, addBody);
        node.Send(msg);
		msg.reset();
        auto res = node.Wait();
        auto* addRes = GetBody<Core::MsgInventoryUpdateResBody>(res);
        std::cout << std::format("  추가: status={} itemID={} qty={} slot={}\n",
            addRes->resStatus, addRes->itemID, addRes->itemQuantity, addRes->slot);
        res.reset();

        // 제거 (HP포션 2개)
        Core::MsgInventoryUpdateBody removeBody{};
        removeBody.characterID = CHAR_A;
        removeBody.itemID = 1;
        removeBody.op = 2;
        removeBody.change = -2;
        auto msg2 = MakeMsg(Core::MSG_INVENTORY_UPDATE, SESSION_A, removeBody);
        node.Send(msg2);
        msg2.reset();
        res = node.Wait();
        auto* removeRes = GetBody<Core::MsgInventoryUpdateResBody>(res);
        std::cout << std::format("  제거: status={} itemID={} qty={}\n",
            removeRes->resStatus, removeRes->itemID, removeRes->itemQuantity);
        res.reset();

        // 조회 (3개 남아있어야 함)
        Core::MsgInventoryReqBody reqBody{};
        reqBody.characterID = CHAR_A;
        auto msg3 = MakeMsg(Core::MSG_INVENTORY_REQ, SESSION_A, reqBody);
        node.Send(msg3);
        msg3.reset();
        res = node.Wait();
        auto* invRes = GetBody<Core::MsgInventoryResBody>(res);
        std::cout << std::format("  조회: status={} count={}\n", invRes->resStatus, invRes->itemCount);
        for (int i = 0; i < invRes->itemCount; ++i)
            std::cout << std::format("    slot={} itemID={} qty={}\n",
                invRes->items[i].slot, invRes->items[i].itemID, invRes->items[i].quantity);
        res.reset();
    }

    // ----------------------------------------------------------------
    // 2. Currency (Gold) 추가/조회
    // ----------------------------------------------------------------
    inline void Test2_Currency(const Core::IItemData& items) {
        std::cout << "\n=== [2] Currency (Gold) 추가/조회 ===\n";
        CacheNode node(items);
        WarmUp(node, CHAR_A, SESSION_A);

        Core::MsgCurrencyReqBody reqBody{};
        reqBody.characterID = CHAR_A;
        reqBody.requestID = 2001;
        auto msg1 = MakeMsg(Core::MSG_CURRENCY_REQ, SESSION_A, reqBody);
        node.Send(msg1);
        msg1.reset();
        auto res1 = node.Wait();
        auto* reqRes = GetBody<Core::MsgCurrencyResBody>(res1);
        std::cout << std::format("  조회: status={} gold={}\n", reqRes->resStatus, reqRes->gold);
        res1.reset();

        Core::MsgCurrencyDepositBody depositBody{};
        depositBody.characterID = CHAR_A;
        depositBody.gold = 10000;
        auto msg2 = MakeMsg(Core::MSG_CURRENCY_DEPOSIT, SESSION_A, depositBody);
        node.Send(msg2);
        msg2.reset();
        auto res2 = node.Wait();
        auto* depositRes = GetBody<Core::MsgCurrencyDepositResBody>(res2);
        std::cout << std::format("  입금: status={} gold={}\n", depositRes->resStatus, depositRes->gold);
        res2.reset();

    }

    // ----------------------------------------------------------------
    // 3. Diamond 추가/조회
    // ----------------------------------------------------------------
    inline void Test3_Diamond(const Core::IItemData& items) {
        std::cout << "\n=== [3] Diamond 추가/조회 ===\n";
        CacheNode node(items);
        WarmUp(node, CHAR_A, SESSION_A);

        Core::MsgDiamondReqBody reqBody{};
        reqBody.characterID = CHAR_A;
        reqBody.requestID = 3001;
        auto msg2 = MakeMsg(Core::MSG_DIAMOND_REQ, SESSION_A, reqBody);
        node.Send(msg2);
        msg2.reset();
        auto res1 = node.Wait();
        auto* reqRes = GetBody<Core::MsgDiamondResBody>(res1);
        std::cout << std::format("  조회: status={} diamond={} earned={} spent={}\n",reqRes->resStatus, reqRes->diamond, reqRes->totalEarned, reqRes->totalSpent);
        res1.reset();

        Core::MsgDiamondDepositBody depositBody{};
        depositBody.characterID = CHAR_A;
        depositBody.diamond = 500;
        auto msg = MakeMsg(Core::MSG_DIAMOND_DEPOSIT, SESSION_A, depositBody);
        node.Send(msg);
        msg.reset();
        auto res2 = node.Wait();
        auto* depositRes = GetBody<Core::MsgDiamondDepositResBody>(res2);
        std::cout << std::format("  입금: status={} diamond={}\n", depositRes->resStatus, depositRes->diamond);
        res2.reset();

    }

    // ----------------------------------------------------------------
    // 4. Bazaar 기본 동작 (REGISTER → BUY → CHECK_OUTBOX 배송 → CLAIM)
    //    + 중복 배송 방어 (CheckOutbox 2회 → 수량 불변)
    // ----------------------------------------------------------------
    inline void Test4_BazaarBasic(const Core::IItemData& items) {
        std::cout << "\n=== [4] Bazaar 기본 동작 (REGISTER → BUY → 배송 → CLAIM) ===\n";

        DBChecker db;
        db.CleanupBazaar();

        {
            CacheNode seller(items, "seller");
            CacheNode buyer(items, "buyer");
            WarmUp(seller, CHAR_A, SESSION_A);
            WarmUp(buyer, CHAR_B, SESSION_B);

            // seller: 철검 1개 추가
            Core::MsgInventoryUpdateBody addItem{};
            addItem.characterID = CHAR_A;
            addItem.itemID = 3; // 철검
            addItem.op = 1;
            addItem.change = 1;
            auto msg = MakeMsg(Core::MSG_INVENTORY_UPDATE, SESSION_A, addItem);
            seller.Send(msg);
            msg.reset();
            const auto inventorySlot = WaitForAddedInventorySlot(seller);

            // buyer: 다이아 충전
            Core::MsgDiamondDepositBody diamondDeposit{};
            diamondDeposit.characterID = CHAR_B;
            diamondDeposit.diamond = 1000;
            auto msg2 = MakeMsg(Core::MSG_DIAMOND_DEPOSIT, SESSION_B, diamondDeposit);
            buyer.Send(msg2);
            msg2.reset();
            buyer.Wait();

            std::cout << "  [등록 전]\n";
            db.PrintDiamond(CHAR_A);
            db.PrintDiamond(CHAR_B);

            // REGISTER
            Core::MsgBazaarRegisterBody regBody{};
            regBody.characterID = CHAR_A;
            regBody.itemID = 3;
            regBody.quantity = 1;
            regBody.price = 100;
            regBody.requestID = 4001;
            regBody.inventorySlot = inventorySlot;
            auto msg3 = MakeMsg(Core::MSG_BAZAAR_REGISTER, SESSION_A, regBody);
            seller.Send(msg3);
            msg3.reset();
            auto regRes_raw = seller.Wait();
            uint64_t listingID = db.FetchLatestListingID(CHAR_A);
            std::cout << std::format("  REGISTER: status={} listingID={}\n",
                GetBody<Core::MsgBazaarRegisterResBody>(regRes_raw)->resStatus, listingID);
            regRes_raw.reset();
            db.PrintListing(listingID);

            // BUY — outbox에 READY 기록까지만, 아이템 지급은 CHECK_OUTBOX가 수행
            Core::MsgBazaarBuyBody buyBody{};
            buyBody.characterID = CHAR_B;
            buyBody.listingID = listingID;
            auto msg4 = MakeMsg(Core::MSG_BAZAAR_BUY, SESSION_B, buyBody);
            buyer.Send(msg4);
            msg4.reset();
            auto buyRes_raw = buyer.Wait();
            auto* buyRes = GetBody<Core::MsgBazaarBuyResBody>(buyRes_raw);
            std::cout << std::format("  BUY: status={} itemID={} qty={} spent={}\n",
                buyRes->resStatus, buyRes->itemID, buyRes->quantity, buyRes->diamondSpent);
            buyRes_raw.reset();
            db.PrintListing(listingID);
            db.PrintBazaarLog(listingID);
            db.PrintOutbox(CHAR_B); // READY여야 함

            // CHECK_OUTBOX #1 — 배송 (기대: delivered=1)
            auto out1 = SendCheckOutbox(buyer, CHAR_B, SESSION_B);
            std::cout << std::format("  CHECK_OUTBOX #1: status={} delivered={} duplicated={} blocked={}\n",
                out1.resStatus, out1.deliveredCount, out1.duplicatedCount, out1.blockedCount);
            uint16_t countAfterDeliver = PrintInventory(buyer, CHAR_B, SESSION_B);

            // CHECK_OUTBOX #2 — 중복 배송 방어 (기대: delivered=0, duplicated=1, 수량 불변)
            auto out2 = SendCheckOutbox(buyer, CHAR_B, SESSION_B);
            std::cout << std::format("  CHECK_OUTBOX #2 (dedup): delivered={} duplicated={} (기대: 0, 1)\n",
                out2.deliveredCount, out2.duplicatedCount);
            uint16_t countAfterDup = PrintInventory(buyer, CHAR_B, SESSION_B);
            std::cout << std::format("  중복 방어: {}\n",
                (out2.deliveredCount == 0 && countAfterDeliver == countAfterDup) ? "OK (수량 불변)" : "FAIL");

            // CLAIM — seller 다이아 정산
            Core::MsgBazaarClaimBody claimBody{};
            claimBody.characterID = CHAR_A;
            claimBody.listingID = listingID;
            auto msg5 = MakeMsg(Core::MSG_BAZAAR_CLAIM, SESSION_A, claimBody);
            seller.Send(msg5);
            msg5.reset();
            auto claimRes_raw = seller.Wait();
            auto* claimRes = GetBody<Core::MsgBazaarClaimResBody>(claimRes_raw);
            std::cout << std::format("  CLAIM: status={} diamond={}\n",
                claimRes->resStatus, claimRes->diamondClaimed);
            claimRes_raw.reset();
            // 스코프 종료 → CleanUp이 dirty flush → outbox CLAIMED 전환
        }

        std::cout << "  [완료 후]\n";
        db.PrintDiamond(CHAR_A);  // 다이아 증가 확인
        db.PrintDiamond(CHAR_B);  // 다이아 감소 확인
        db.PrintOutbox(CHAR_B);   // CLAIMED여야 함 (flush 후 claim 완료)
    }

    // ----------------------------------------------------------------
    // 5. Seller 종료 후 Buyer BUY + Seller 재접속 CLAIM
    // ----------------------------------------------------------------
    inline void Test5_SellerOffline(const Core::IItemData& items) {
        std::cout << "\n=== [5] Seller 종료 후 동작 ===\n";

        DBChecker db;
        db.CleanupBazaar();

        uint64_t listingID = 0;

        // seller: REGISTER 후 종료
        {
            CacheNode seller(items, "seller");
            WarmUp(seller, CHAR_A, SESSION_A);
            Core::MsgInventoryUpdateBody addItem{};
            addItem.characterID = CHAR_A;
            addItem.itemID = 4; // 철방패
            addItem.op = 1;
            addItem.change = 1;
            auto msg1 = MakeMsg(Core::MSG_INVENTORY_UPDATE, SESSION_A, addItem);
            seller.Send(msg1);
            msg1.reset();

            const auto inventorySlot = WaitForAddedInventorySlot(seller);

            Core::MsgBazaarRegisterBody regBody{};
            regBody.characterID = CHAR_A;
            regBody.itemID = 4;
            regBody.quantity = 1;
            regBody.price = 200;
            regBody.requestID = 5001;
            regBody.inventorySlot = inventorySlot;
            auto msg2 = MakeMsg(Core::MSG_BAZAAR_REGISTER, SESSION_A, regBody);
            seller.Send(msg2);
            msg2.reset();

            auto regRes_raw = seller.Wait();
            listingID = db.FetchLatestListingID(CHAR_A);
            std::cout << std::format("  REGISTER: listingID={}\n", listingID);
            regRes_raw.reset();
            // CacheNode 소멸 → CleanUp
        }
        std::cout << "  Seller 종료\n";
        db.PrintListing(listingID);

        // buyer: seller 없는 상태에서 BUY
        {
            CacheNode buyer(items, "buyer");
            WarmUp(buyer, CHAR_B, SESSION_B);
            Core::MsgDiamondDepositBody diamondDeposit{};
            diamondDeposit.characterID = CHAR_B;
            diamondDeposit.diamond = 1000;
            auto msg1 = MakeMsg(Core::MSG_DIAMOND_DEPOSIT, SESSION_B, diamondDeposit);
            buyer.Send(msg1);
            msg1.reset();
            buyer.Wait();

            Core::MsgBazaarBuyBody buyBody{};
            buyBody.characterID = CHAR_B;
            buyBody.listingID = listingID;
            auto msg2 = MakeMsg(Core::MSG_BAZAAR_BUY, SESSION_B, buyBody);
            buyer.Send(msg2);
            msg2.reset();
            auto buyRes_raw = buyer.Wait();
            std::cout << std::format("  BUY (seller 오프라인): status={}\n",
                GetBody<Core::MsgBazaarBuyResBody>(buyRes_raw)->resStatus);
            buyRes_raw.reset();
        }
        db.PrintListing(listingID);

        // seller: 재접속 후 CLAIM
        {
            CacheNode seller(items, "seller");
            WarmUp(seller, CHAR_A, SESSION_A);
            Core::MsgBazaarClaimBody claimBody{};
            claimBody.characterID = CHAR_A;
            claimBody.listingID = listingID;
            auto msg = MakeMsg(Core::MSG_BAZAAR_CLAIM, SESSION_A, claimBody);
            seller.Send(msg);
            msg.reset();
            auto claimRes_raw = seller.Wait();
            auto* claimRes = GetBody<Core::MsgBazaarClaimResBody>(claimRes_raw);
            std::cout << std::format("  CLAIM (재접속): status={} diamond={}\n",
                claimRes->resStatus, claimRes->diamondClaimed);
            claimRes_raw.reset();
        }

        // buyer: 재접속 후 아이템 수령 — outbox 패턴의 대표 시나리오
        // (구매 시점에 못 받았어도 재접속 CheckOutbox로 유실 없이 수령)
        {
            CacheNode buyer(items, "buyer");
            WarmUp(buyer, CHAR_B, SESSION_B);
            auto out = SendCheckOutbox(buyer, CHAR_B, SESSION_B);
            std::cout << std::format("  CHECK_OUTBOX (buyer 재접속): delivered={} duplicated={}\n",
                out.deliveredCount, out.duplicatedCount);
            PrintInventory(buyer, CHAR_B, SESSION_B); // 철방패(4) 수령 확인
        }

        std::cout << "  [완료 후]\n";
        db.PrintDiamond(CHAR_A);
        db.PrintDiamond(CHAR_B);
        db.PrintOutbox(CHAR_B); // CLAIMED여야 함
    }

    // ----------------------------------------------------------------
    // 6. Crash 테스트 (exactly-once 배송 검증) — Debug 빌드
    //
    // 1단계: set CRASH_POINT=DELIVER 또는 CLAIM 후 실행 → abort
    //   DELIVER: 배송 반영 후 flush 전 → 기대 DB: 인벤토리에 아이템 없음 + outbox READY
    //   CLAIM:   flush 후 outbox CLAIM 전 → 기대 DB: 인벤토리에 아이템 있음 + outbox READY
    // 2단계: 환경변수 지우고 set CRASH_VERIFY=1 후 재실행 (cleanup 없음)
    //   기대: 수량 = 재시도 전 + delivered (유실/중복 없음), 종료 후 outbox CLAIMED
    //   (DELIVER 크래시였다면 delivered=1 재배송, CLAIM 크래시였다면 duplicated=1 스킵)
    // ----------------------------------------------------------------
    inline void Test6_Crash(const Core::IItemData& items) {
        DBChecker db;

        std::string crashPoint = Cache::GetEnvVar("CRASH_POINT");
        if (!crashPoint.empty()) {
            std::cout << std::format("\n=== [6] Crash 1단계: CRASH_POINT={} ===\n", crashPoint);
            db.CleanupBazaar();

            // seller: 철검 등록
            {
                CacheNode seller(items, "seller");
                WarmUp(seller, CHAR_A, SESSION_A);
                Core::MsgInventoryUpdateBody addItem{};
                addItem.characterID = CHAR_A;
                addItem.itemID = 3;
                addItem.op = 1;
                addItem.change = 1;
                auto msg1 = MakeMsg(Core::MSG_INVENTORY_UPDATE, SESSION_A, addItem);
                seller.Send(msg1);
                msg1.reset();
                const auto inventorySlot = WaitForAddedInventorySlot(seller);

                Core::MsgBazaarRegisterBody regBody{};
                regBody.characterID = CHAR_A;
                regBody.itemID = 3;
                regBody.quantity = 1;
                regBody.price = 100;
                regBody.requestID = 6001;
                regBody.inventorySlot = inventorySlot;
                auto msg2 = MakeMsg(Core::MSG_BAZAAR_REGISTER, SESSION_A, regBody);
                seller.Send(msg2);
                msg2.reset();
                seller.Wait();
                std::cout << "  REGISTER 완료\n";
            }
            uint64_t listingID = db.FetchLatestListingID(CHAR_A);

            // buyer: BUY → CHECK_OUTBOX → 크래시
            {
                CacheNode buyer(items, "buyer");
                WarmUp(buyer, CHAR_B, SESSION_B);
                Core::MsgDiamondDepositBody dd{};
                dd.characterID = CHAR_B;
                dd.diamond = 1000;
                auto msg1 = MakeMsg(Core::MSG_DIAMOND_DEPOSIT, SESSION_B, dd);
                buyer.Send(msg1);
                msg1.reset();
                buyer.Wait();

                Core::MsgBazaarBuyBody buyBody{};
                buyBody.characterID = CHAR_B;
                buyBody.listingID = listingID;
                auto msg2 = MakeMsg(Core::MSG_BAZAAR_BUY, SESSION_B, buyBody);
                buyer.Send(msg2);
                msg2.reset();
                buyer.Wait();
                std::cout << "  BUY 완료 — outbox READY:\n";
                db.PrintOutbox(CHAR_B);

                // CRASH_POINT=DELIVER: 여기서 abort (배송 반영 직후, flush 전)
                auto out = SendCheckOutbox(buyer, CHAR_B, SESSION_B);
                std::cout << std::format("  CHECK_OUTBOX: delivered={}\n", out.deliveredCount);
                // CRASH_POINT=CLAIM: 스코프 종료 → CleanUp flush 중 abort (blob durable 후, CLAIM 전)
            }
            std::cout << "  크래시 미발생 — CRASH_POINT 값 확인 필요 (DELIVER/CLAIM)\n";
            return;
        }

        // 2단계: 복구 검증 — cleanup 없이 크래시 당시 DB 상태에서 시작
        std::cout << "\n=== [6] Crash 2단계: 복구 검증 ===\n";
        std::cout << "  [복구 전 outbox]\n";
        db.PrintOutbox(CHAR_B);
        {
            CacheNode buyer(items, "buyer");
            WarmUp(buyer, CHAR_B, SESSION_B);
            std::cout << "  [재시도 전]\n";
            PrintInventory(buyer, CHAR_B, SESSION_B);

            auto out = SendCheckOutbox(buyer, CHAR_B, SESSION_B);
            std::cout << std::format("  CHECK_OUTBOX: delivered={} duplicated={} (DELIVER 크래시→1/0, CLAIM 크래시→0/1)\n",
                out.deliveredCount, out.duplicatedCount);

            // 인벤토리는 실행 간 누적되므로 절대값이 아니라 변화량으로 검증:
            // 재시도 후 수량 = 재시도 전 + delivered (DELIVER 크래시→+1, CLAIM 크래시→불변)
            std::cout << "  [재시도 후 — 수량이 '재시도 전 + delivered'여야 함 (유실/중복 없음)]\n";
            PrintInventory(buyer, CHAR_B, SESSION_B);
            // 스코프 종료 → CleanUp이 동기적으로 flush → CLAIM까지 완료됨 (sleep 불필요)
        }
        std::cout << "  [종료 후 outbox — CLAIMED여야 함]\n";
        db.PrintOutbox(CHAR_B);
    }

    // ----------------------------------------------------------------
    // 7. 동시 구매 경쟁
    // ----------------------------------------------------------------
    inline void Test7_Race(const Core::IItemData& items) {
        std::cout << "\n=== [7] 동시 구매 경쟁 ===\n";

        constexpr int BUYER_COUNT = 10; // 동시 buyer (CHAR 20~29)
        constexpr int LISTING_COUNT = 5;  // 경쟁 listing 수

        DBChecker db;
        db.CleanupBazaar();

        // seller: listing LISTING_COUNT개 등록
        std::vector<uint64_t> listingIDs;
        {
            CacheNode seller(items, "seller");
            WarmUp(seller, CHAR_A, SESSION_A);
            for (int i = 0; i < LISTING_COUNT; ++i) {
                Core::MsgInventoryUpdateBody addItem{};
                addItem.characterID = CHAR_A;
                addItem.itemID = 1; // HP포션
                addItem.op = 1;
                addItem.change = 1;
                auto msg1 = MakeMsg(Core::MSG_INVENTORY_UPDATE, SESSION_A, addItem);
                seller.Send(msg1);
                msg1.reset();
                const auto inventorySlot = WaitForAddedInventorySlot(seller);

                Core::MsgBazaarRegisterBody regBody{};
                regBody.characterID = CHAR_A;
                regBody.itemID = 1;
                regBody.quantity = 1;
                regBody.price = 50;
                regBody.requestID = 7001;
                regBody.inventorySlot = inventorySlot;
                auto msg2 = MakeMsg(Core::MSG_BAZAAR_REGISTER, SESSION_A, regBody);
                seller.Send(msg2);
                msg2.reset();
                auto regRes_raw = seller.Wait();
                auto listingID = db.FetchLatestListingID(CHAR_A);
                std::cout << "listingID: " << listingID << "\n";  // 확인
                listingIDs.push_back(listingID);
                regRes_raw.reset();
            }
            std::cout << std::format("  {}개 listing 등록 완료\n", listingIDs.size());
        }

        auto snapshot_before = db.Snapshot();

        // buyer BUYER_COUNT개 동시 BUY
        std::vector<std::unique_ptr<CacheNode>> buyers;
        for (int i = 0; i < BUYER_COUNT; ++i)
            buyers.push_back(std::make_unique<CacheNode>(items, "race-buyer-" + std::to_string(i)));
        std::vector<std::thread> threads;
        std::atomic<int> successCount{ 0 };
        std::atomic<int> failCount{ 0 };

        for (int i = 0; i < BUYER_COUNT; ++i) {
            threads.emplace_back([&, i]() {
                uint64_t charID = CHAR_LOAD_BASE + i;
                uint64_t sessionID = SESSION_B + 100 + i;

                auto& buyer = *buyers[i];
                WarmUp(buyer, charID, sessionID);

                Core::MsgDiamondDepositBody diamondDeposit{};
                diamondDeposit.characterID = charID;
                diamondDeposit.diamond = 10000;
                auto msg1 = MakeMsg(Core::MSG_DIAMOND_DEPOSIT, sessionID, diamondDeposit);
                buyer.Send(msg1);
                msg1.reset();
                buyer.Wait();

                for (uint64_t lid : listingIDs) {
                    Core::MsgBazaarBuyBody buyBody{};
                    buyBody.characterID = charID;
                    buyBody.listingID = lid;
                    auto msg2 = MakeMsg(Core::MSG_BAZAAR_BUY, sessionID, buyBody);
                    buyer.Send(msg2);
                    msg2.reset();

                    auto res = buyer.Wait();
                    if (!res) continue;
                    if (GetBody<Core::MsgBazaarBuyResBody>(res)->resStatus == 1)
                        ++successCount;
                    else
                        ++failCount;
                    res.reset();
                }
                });
        }
        for (auto& t : threads) t.join();
        buyers.clear(); // Stop and final flush run on the main thread before the DB snapshot.

        auto snapshot_after = db.Snapshot();

        std::cout << std::format("  결과: 성공={} 실패={}\n", successCount.load(), failCount.load());
        std::cout << std::format("  기대: 성공={} 실패={}\n",
            LISTING_COUNT, BUYER_COUNT * LISTING_COUNT - LISTING_COUNT);
        db.PrintDiff(snapshot_before, snapshot_after);
    }

    static void WarmUp(CacheNode& node, uint64_t charID, uint64_t sessionID) {
        // 인벤토리
        Core::MsgInventoryReqBody invReq{};
        invReq.characterID = charID;
        auto msg1 = MakeMsg(Core::MSG_INVENTORY_REQ, sessionID, invReq);
        node.Send(msg1);
        msg1.reset();
        node.Wait();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));

        // currency
        Core::MsgCurrencyReqBody curReq{};
        curReq.characterID = charID;
        auto msg2 = MakeMsg(Core::MSG_CURRENCY_REQ, sessionID, curReq);
        node.Send(msg2);
        msg2.reset();
        node.Wait();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    // ----------------------------------------------------------------
    // 8. 부하 테스트 - 단일 listing 최대 lock 경합
    // ----------------------------------------------------------------
    inline void Test8_LockContention(const Core::IItemData& items) {
        std::cout << "\n=== [8] 부하 테스트 - lock 경합 ===\n";

        // mysql max connection 기본값 151

        constexpr int SERVER_COUNT = 20;
        constexpr int BUYER_PER_SERVER = 2; // 서버당 동시 요청
        constexpr int TOTAL_BUYERS = SERVER_COUNT * BUYER_PER_SERVER;

        DBChecker db;
        db.CleanupBazaar();

        // seller: listing 1개 등록
        uint64_t listingID = 0;
        {
            CacheNode seller(items, "seller");
            WarmUp(seller, CHAR_A, SESSION_A);

            Core::MsgInventoryUpdateBody addItem{};
            addItem.characterID = CHAR_A;
            addItem.itemID = 1;
            addItem.op = 1;
            addItem.change = 1;
            auto msg1 = MakeMsg(Core::MSG_INVENTORY_UPDATE, SESSION_A, addItem);
            seller.Send(msg1);
            msg1.reset();
            const auto inventorySlot = WaitForAddedInventorySlot(seller);

            Core::MsgBazaarRegisterBody regBody{};
            regBody.characterID = CHAR_A;
            regBody.itemID = 1;
            regBody.quantity = 1;
            regBody.price = 50;
            regBody.requestID = 8001;
            regBody.inventorySlot = inventorySlot;
            auto msg2 = MakeMsg(Core::MSG_BAZAAR_REGISTER, SESSION_A, regBody);
            seller.Send(msg2);
            msg2.reset();
            auto regRes_raw = seller.Wait();
            std::cout << "Registerd\n";
            regRes_raw.reset();
        }
		listingID = db.FetchLatestListingID(CHAR_A);
        // DB 스냅샷 + lock time 기록
        auto snapshot_before = db.Snapshot();
        auto lockTimeBefore = db.QuerySingle("Innodb_row_lock_time");

        std::vector<std::unique_ptr<CacheNode>> buyers;
        for (int i = 0; i < TOTAL_BUYERS; ++i)
            buyers.push_back(std::make_unique<CacheNode>(items, "load-buyer-" + std::to_string(i)));
        std::vector<std::thread> threads;
        std::atomic<int> successCount{ 0 };
        std::atomic<int> failCount{ 0 };

        for (int s = 0; s < SERVER_COUNT; ++s) {
            for (int b = 0; b < BUYER_PER_SERVER; ++b) {
                threads.emplace_back([&, s, b]() {
                    int idx = s * BUYER_PER_SERVER + b;
                    uint64_t charID = CHAR_LOAD_BASE + idx;
                    uint64_t sessionID = SESSION_B + 200 + idx;

                    auto& buyer = *buyers[idx];
                    WarmUp(buyer, charID, sessionID);

                    Core::MsgDiamondDepositBody diamondDeposit{};
                    diamondDeposit.characterID = charID;
                    diamondDeposit.diamond = 10000;
                    auto msg1 = MakeMsg(Core::MSG_DIAMOND_DEPOSIT, sessionID, diamondDeposit);
                    buyer.Send(msg1);
                    msg1.reset();
                    buyer.Wait();

                    Core::MsgBazaarBuyBody buyBody{};
                    buyBody.characterID = charID;
                    buyBody.listingID = listingID;
                    auto msg2 = MakeMsg(Core::MSG_BAZAAR_BUY, sessionID, buyBody);
                    buyer.Send(msg2);
                    msg2.reset();

                    auto res = buyer.Wait();
                    if (!res) return;
                    if (GetBody<Core::MsgBazaarBuyResBody>(res)->resStatus == 1)
                        ++successCount;
                    else
                        ++failCount;
                    res.reset();
                    });
            }
        }
        for (auto& t : threads) t.join();
        buyers.clear(); // Stop and final flush run on the main thread before the DB snapshot.

        auto snapshot_after = db.Snapshot();
        auto lockTimeAfter = db.QuerySingle("Innodb_row_lock_time");
        auto lockWaitAvg = db.QuerySingle("Innodb_row_lock_time_avg");

        std::cout << std::format("  결과: 성공={} 실패={} (기대: 성공=1 실패={})\n",
            successCount.load(), failCount.load(), TOTAL_BUYERS - 1);
        db.PrintDiff(snapshot_before, snapshot_after);
        std::cout << std::format("  lock_time+={} ms  lock_time_avg={} ms\n",
            lockTimeAfter - lockTimeBefore, lockWaitAvg);
    }

    inline void Test9_CancelOutbox() {
        std::cout << "\n=== [9] CANCEL durable return and idempotent retry ===\n";
        DBChecker db;
        db.CleanupBazaar();
        auto insert = std::unique_ptr<sql::PreparedStatement>(db.conn->prepareStatement(
            "INSERT INTO bazaar (item_id, seller_id, item_type, quantity, price, status, listed_at) "
            "VALUES (1, ?, 1, 40000, 100, 'TRADING', NOW())"));
        insert->setUInt64(1, CHAR_A);
        if (!(insert->executeUpdate() == 1))
            throw std::runtime_error("Listing insert failed");
        auto listingID = db.FetchLatestListingID(CHAR_A);
        uint64_t originalEvent = 0;
        auto cancel = [&](bool expectedPending) {
            auto stmt = std::unique_ptr<sql::PreparedStatement>(db.conn->prepareStatement("CALL sp_bazaar_cancel(?, ?)"));
            stmt->setUInt64(1, listingID);
            stmt->setUInt64(2, CHAR_A);
            {
                auto rs = std::unique_ptr<sql::ResultSet>(stmt->executeQuery());
                if (!(rs && rs->next()))
                    throw std::runtime_error("Missing cancel result");
                if (!(rs->getUInt("result") == 1))
                    throw std::runtime_error("Cancel failed");
                if (!(rs->getUInt("quantity") == 40000))
                    throw std::runtime_error("Cancel quantity mismatch");
                if (!((rs->getUInt("delivery_pending") != 0) == expectedPending))
                    throw std::runtime_error("Cancel delivery state mismatch");
                auto event = rs->getUInt64("event_id");
                if (originalEvent == 0) originalEvent = event;
                if (!(event == originalEvent && event != 0))
                    throw std::runtime_error("Cancel event ID changed");
            }
            while (stmt->getMoreResults()) {
                auto extra = std::unique_ptr<sql::ResultSet>(stmt->getResultSet());
            }
        };
        cancel(true); // no inventory/cache access: the return remains durable and READY
        cancel(true); // a lost cancellation response reuses the same event
        auto count = std::unique_ptr<sql::PreparedStatement>(db.conn->prepareStatement(
            "SELECT COUNT(*) AS cnt FROM buyer_outbox WHERE listing_id = ?"));
        count->setUInt64(1, listingID);
        {
            auto rs = std::unique_ptr<sql::ResultSet>(count->executeQuery());
            if (!(rs && rs->next() && rs->getUInt("cnt") == 1))
                throw std::runtime_error("Expected one cancellation outbox entry");
        }
        auto claim = std::unique_ptr<sql::PreparedStatement>(db.conn->prepareStatement(
            "UPDATE buyer_outbox SET delivery_status = 'CLAIMED' WHERE event_id = ?"));
        claim->setUInt64(1, originalEvent);
        if (!(claim->executeUpdate() == 1))
            throw std::runtime_error("Outbox claim failed");
        cancel(false); // a later retry must not deliver a CLAIMED return again
        db.CleanupBazaar();
    }
    // ================================================================
    // 전체 실행
    // ================================================================
    export void RunAll(const Core::IItemData& items) {
        // 실행 모드는 환경변수로 제어 (크래시 테스트는 Debug 빌드)
        // set CRASH_POINT=DELIVER|CLAIM → 크래시 1단계 / set CRASH_VERIFY=1 → 복구 검증(2단계)
        // set TEST_MODE=RACE → 동시 구매 경쟁 / set TEST_MODE=LOAD → lock 경합 부하
        if (!Cache::GetEnvVar("CRASH_POINT").empty() || !Cache::GetEnvVar("CRASH_VERIFY").empty()) {
            Test6_Crash(items);
            return;
        }
        std::string mode = Cache::GetEnvVar("TEST_MODE");
        if (mode == "LOAD") {
            Test8_LockContention(items);
            return;
        }
        if (mode == "RACE") {
            Test7_Race(items);
            return;
        }
        if (mode == "CANCEL") {
            Test9_CancelOutbox();
            return;
        }
        Test1_Inventory(items);
        Test2_Currency(items);
        Test3_Diamond(items);
        Test4_BazaarBasic(items);
        Test5_SellerOffline(items);
        Test9_CancelOutbox();
    }

} // namespace Test
