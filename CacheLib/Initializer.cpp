module;

#include <cstdint>

module Cache.Initializer;
import <chrono>;
import <memory>;
import <string>;
import <utility>;

import Core.Interface.IItemData;
import Cache.Persistence.Dispatcher;
import Cache.Persistence.Flush;
import Cache.DB.Config;
import Cache.DB.Connection;
import Cache.DB.Worker;
import Cache.Storage;
import Cache.Storage.Inventory;
import Cache.Storage.Currency;
import Cache.Profile;
import Cache.Message.Queue;
import Cache.Message.Dispatcher;
import Cache.Message.ResponseSender;
import Cache.Bazaar.Registration;
import Cache.Handler.Bazaar;
import Cache.Handler.Currency;
import Cache.Handler.Diamond;
import Cache.Handler.Inventory;
import Cache.Handler.Character;
import Cache.Persistence.WAL;
import Core.LoggerGlobal;

namespace Cache {
    // 제약: 선언 순서가 생성 순서다. 인터페이스 포인터로 넘기는 멤버(sendRelay)는 받는 멤버보다 먼저 선언해야 한다.
    struct Initializer::Components {
        MessageQueueRelay sendRelay;
        DBConnectionPool<DBConnectionGame> connectionPoolGame;
        DBConnectionPool<DBConnectionBazaar> connectionPoolBazaar;
        DBWorker<DBConnectionGame> dbWorkerGame;
        DBWorker<DBConnectionBazaar> dbWorkerBazaar;
        CacheStorageInventory cache_inventory;
        CacheStorageCurrency cache_currency;
        ProfileCache cache_profile;
        BazaarRegistration bazaarRegistration;
        CacheFlush flush;
        FlushDispatcher dispatcher;
        WALManager walManager;
        CacheResponseSender responses;
        BazaarHandler bazaarHandler;
        CurrencyHandler currencyHandler;
        DiamondHandler diamondHandler;
        InventoryHandler inventoryHandler;
        CharacterHandler characterHandler;
        MessageDispatcher messageDispatcher;
        InMemoryQueue recvMQ;
        Core::IDurableLog* const durableLogger;

        Components(Core::ICachedClock& clock, Core::IMessagePool& messagePool, const Core::ICacheResponseWriter& responseWriter,
            const Core::IItemData& items, Core::IDurableLog* durableLog, std::chrono::milliseconds walFsyncInterval, std::string walPrefix)
            : dbWorkerGame(connectionPoolGame, GAME_DB_WORKER_THREADPOOL_SIZE)
            , dbWorkerBazaar(connectionPoolBazaar, BAZAAR_DB_WORKER_THREADPOOL_SIZE)
            , cache_inventory(dbWorkerGame, clock, items)
            , cache_currency(dbWorkerGame, clock)
            , cache_profile(dbWorkerGame)
            , bazaarRegistration(cache_inventory, cache_currency, dbWorkerBazaar, items)
            , flush(connectionPoolGame, connectionPoolBazaar, cache_inventory, cache_currency, items,
                [this](uint64_t characterID, uint64_t flushedLsn) { walManager.OnInventoryFlushed(characterID, flushedLsn); })
            , dispatcher(flush, cache_inventory, cache_currency, clock)
            , walManager(cache_inventory, connectionPoolGame, items, walFsyncInterval, std::move(walPrefix))
            , responses(sendRelay, responseWriter, messagePool)
            , bazaarHandler(responses, dbWorkerBazaar, cache_inventory, bazaarRegistration)
            , currencyHandler(responses, cache_currency)
            , diamondHandler(responses, dbWorkerBazaar)
            , inventoryHandler(responses, cache_inventory)
            , characterHandler(responses, dbWorkerGame, cache_inventory, cache_profile)
            , messageDispatcher(bazaarHandler, currencyHandler, diamondHandler, inventoryHandler, characterHandler)
            , recvMQ(messageDispatcher, messagePool, durableLog)
            , durableLogger(durableLog) {}
    };

    Initializer::Initializer(Core::ICachedClock& clock, Core::IMessagePool& messagePool,
        const Core::ICacheResponseWriter& responseWriter, const Core::IItemData& items, Core::IDurableLog* durableLogger,
        std::chrono::milliseconds walFsyncInterval, std::string walPrefix)
        : m(std::make_unique<Components>(clock, messagePool, responseWriter, items, durableLogger, walFsyncInterval, std::move(walPrefix))) {}

    Initializer::~Initializer() {
        Shutdown();
    }

    void Initializer::InjectDependencies(Core::IMessageQueue* sendMQ) {
        m->sendRelay.Bind(sendMQ);
    }

    void Initializer::Start() {
        auto& c = *m;
        c.dbWorkerGame.Start();
        c.dbWorkerBazaar.Start();
        c.flush.Start();
        c.walManager.Start();
        c.dispatcher.Start();
        c.recvMQ.Start();
    }

    bool Initializer::CheckReady() {
        auto& c = *m;
        if (c.durableLogger == nullptr) {
            Core::sysLogger->LogError("Initializer", "durable logger not provided", {{"func", __func__}});
            return false;
        }
        return c.sendRelay.IsBound();
    }

    void Initializer::Shutdown() {
        auto& c = *m;
        c.recvMQ.Stop();
        c.dbWorkerBazaar.Stop();
        c.dbWorkerGame.Stop();
        // 제약: DB 콜백에서도 인벤토리·재화가 변경될 수 있다(예: 판매 등록 롤백).
        // 최종 dirty 스냅샷을 생성하기 전에 DB 콜백 처리를 완료한다.
        c.dispatcher.Stop();  // 인벤토리·재화의 최종 dirty 데이터 저장
        c.flush.Stop();  // 잔여 flush 작업 처리
        c.walManager.Stop();
    }

    Core::IMessageQueue* Initializer::GetMessageQueue() {
        return static_cast<Core::IMessageQueue*>(&m->recvMQ);
    }

    Core::IInventoryOperations* Initializer::GetInventoryOperations() {
        return &m->cache_inventory;
    }

    Core::IProfileCache* Initializer::GetProfileCache() {
        return static_cast<Core::IProfileCache*>(&m->cache_profile);
    }
}
