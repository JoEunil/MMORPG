module;

#include <cstdint>

export module Cache.Bazaar.Result;
import <algorithm>;
import <initializer_list>;
import <iterator>;
import <limits>;
import <stdexcept>;
import Cache.DB.IResultReader;
import Cache.Storage;
import Cache.Storage.Inventory;
import Core.Cache.Message.Types;

namespace Cache {
    Core::MsgBazaarListing ReadBazaarListing(IResultReader& result) {
        const uint64_t itemID = result.getUInt64("item_id");
        const int64_t quantity = result.getInt64("quantity");
        if (itemID == 0 || itemID > std::numeric_limits<uint32_t>::max()
            || quantity <= 0 || quantity > std::numeric_limits<uint16_t>::max())
            throw std::runtime_error("listing value range");

        Core::MsgBazaarListing row{};
        row.listingID = result.getUInt64("listing_id");
        row.sellerCharacterID = result.getUInt64("seller_id");
        if (row.listingID == 0 || row.sellerCharacterID == 0)
            throw std::runtime_error("invalid listing or seller");
        row.itemID = static_cast<uint32_t>(itemID);
        row.quantity = static_cast<uint16_t>(quantity);
        row.price = result.getUInt64("price");
        row.registeredAt = result.getUInt64("listed_at");
        return row;
    }
}

export namespace Cache {
    void ParseBazaarSearchResult(IResultReader* result, uint32_t requestID, Core::MsgBazaarSearchResBody& body) {
        body = {};
        body.requestID = requestID;
        if (result == nullptr)
            return;
        try {
            while (body.count < Core::MAX_BAZAAR_SEARCH_RESULT && result->next()) {
                auto row = ReadBazaarListing(*result);
                row.status = 0; // 검색 쿼리는 판매 중(TRADING)인 매물만 조회한다.
                body.listings[body.count++] = row;
            }
            body.resStatus = 1; // 빈 목록도 조회 성공으로 처리한다.
        }
        catch (...) {
            body = {};
            body.requestID = requestID;
        }
    }

    void ParseBazaarMyListResult(IResultReader* result, uint32_t requestID, uint64_t characterID,
        Core::MsgBazaarMyListResBody& body) {
        body = {};
        body.requestID = requestID;
        body.characterID = characterID;
        if (result == nullptr || characterID == 0)
            return;
        try {
            while (result->next()) {
                if (body.count >= Core::MAX_BAZAAR_MY_LIST)
                    throw std::runtime_error("my list row limit");
                for (const auto* column : { "listing_id", "seller_id", "item_id", "quantity", "price", "listed_at", "status" })
                    if (result->isNull(column))
                        throw std::runtime_error("my list null column");
                auto row = ReadBazaarListing(*result);
                const int64_t status = result->getInt64("status");
                if (status < 0 || status > 2 || row.sellerCharacterID != characterID)
                    throw std::runtime_error("my list invalid status or owner");
                row.status = static_cast<uint8_t>(status);
                body.listings[body.count++] = row;
            }
            body.resStatus = 1;
        }
        catch (...) {
            body = {};
            body.requestID = requestID;
            body.characterID = characterID;
        }
    }

    // 구매 결과를 읽지 못하면 COMMIT 여부를 알 수 없으므로 결과 미확정으로 처리한다.
    void ParseBazaarBuyResult(IResultReader* result, Core::MsgBazaarBuyResBody& body) {
        body = {};
        body.resStatus = 5;
        if (result == nullptr || !result->next()) return;
        for (const auto* column : { "result", "item_id", "quantity", "price" })
            if (result->isNull(column)) throw std::runtime_error("buy null result");
        const int64_t status = result->getInt64("result");
        const uint64_t itemID = result->getUInt64("item_id");
        const uint64_t quantity = result->getUInt64("quantity");
        const uint64_t price = result->getUInt64("price");
        if ((status != 0 && status != 1 && status != 3 && status != 4)
            || itemID > std::numeric_limits<uint32_t>::max()
            || quantity > std::numeric_limits<uint32_t>::max()
            || (status == 1 && (itemID == 0 || quantity == 0))
            || (status != 1 && (itemID != 0 || quantity != 0 || price != 0)))
            throw std::runtime_error("buy invalid result");
        body.resStatus = static_cast<uint8_t>(status);
        body.itemID = static_cast<uint32_t>(itemID);
        body.quantity = static_cast<uint32_t>(quantity);
        body.diamondSpent = price;
    }

    static_assert(Core::MAX_BAZAAR_OUTBOX_LIST == 30, "BAZAAR_QUERY_10 reads LIMIT 30 outbox rows; keep both limits equal.");

    // READY라도 인벤토리에 이미 반영됐다면 CLAIM 전까지 배송 처리 중으로 분류한다.
    void ParseBazaarOutboxListResult(IResultReader* result, const InventoryCacheItem& inventory, Core::MsgBazaarOutboxListResBody& body) {
        body = {};
        if (result == nullptr) return;
        if (inventory.status != CACHE_STATUS::AVAILABLE) {
            body.resStatus = 2;
            return;
        }
        try {
            while (result->next()) {
                if (body.count + body.processingCount >= Core::MAX_BAZAAR_OUTBOX_LIST) throw std::runtime_error("outbox list row limit");
                for (const auto* column : { "event_id", "listing_id", "item_id", "quantity" })
                    if (result->isNull(column)) throw std::runtime_error("outbox list null result");
                const uint64_t eventID = result->getUInt64("event_id");
                const uint64_t listingID = result->getUInt64("listing_id");
                const uint64_t itemID = result->getUInt64("item_id");
                const uint64_t quantity = result->getUInt64("quantity");
                if (eventID == 0 || listingID == 0 || itemID == 0 || itemID > std::numeric_limits<uint32_t>::max() || quantity == 0 || quantity > std::numeric_limits<uint16_t>::max())
                    throw std::runtime_error("outbox list value range");
                if (std::ranges::find(inventory.data.recentEventIds, eventID) != std::end(inventory.data.recentEventIds))
                    ++body.processingCount;
                else body.rows[body.count++] = Core::MsgBazaarOutboxItem{
                    .eventID = eventID,
                    .listingID = listingID,
                    .itemID = static_cast<uint32_t>(itemID),
                    .quantity = static_cast<uint32_t>(quantity)
                };
            }
            body.resStatus = 1;
        }
        catch (...) { body = {}; }
    }

    // 배송 도중 조회에 실패해도 이미 반영된 아이템과 처리 건수는 유지한다.
    template<typename Deliver>
    void DeliverBazaarOutboxResult(IResultReader* result, Deliver&& deliver, Core::MsgBazaarCheckOutboxResBody& body) {
        body = {};
        if (result == nullptr) return;
        body.resStatus = 1;
        try {
            while (result->next()) {
                if (body.deliveredCount + body.duplicatedCount + body.blockedCount >= Core::MAX_BAZAAR_OUTBOX_LIST)
                    throw std::runtime_error("outbox row limit");
                for (const auto* column : { "event_id", "item_id", "quantity" })
                    if (result->isNull(column)) throw std::runtime_error("outbox null result");
                const uint64_t eventID = result->getUInt64("event_id");
                const uint64_t itemID = result->getUInt64("item_id");
                const uint64_t quantity = result->getUInt64("quantity");
                if (itemID > std::numeric_limits<uint32_t>::max()
                    || quantity > std::numeric_limits<uint32_t>::max())
                    throw std::runtime_error("outbox value range");
                switch (deliver(eventID, static_cast<uint32_t>(itemID), static_cast<uint32_t>(quantity))) {
                case CACHE_STATUS::AVAILABLE: ++body.deliveredCount; break;
                case CACHE_STATUS::DUPLICATED: ++body.duplicatedCount; break;
                case CACHE_STATUS::BLOCKED: ++body.blockedCount; return;
                default: body.resStatus = 0; return;
                }
            }
        }
        catch (...) { body.resStatus = 0; }
    }

    // 판매 취소와 outbox 생성은 같은 트랜잭션으로 처리하고, 아이템 반환은 캐시 배송 경로에서 수행한다.
    template<typename Deliver>
    void ParseBazaarCancelResult(IResultReader* result, Deliver&& deliver, Core::MsgBazaarCancelListingResBody& body) {
        body = {};
        body.resStatus = 5;
        if (result == nullptr || !result->next()) throw std::runtime_error("cancel result unavailable");
        for (const auto* column : { "result", "delivery_pending" })
            if (result->isNull(column)) throw std::runtime_error("cancel null result");
        const int64_t status = result->getInt64("result");
        const int64_t pending = result->getInt64("delivery_pending");
        if ((status != 0 && status != 1) || (pending != 0 && pending != 1))
            throw std::runtime_error("cancel invalid result");
        if (status == 1 && pending == 1) {
            for (const auto* column : { "event_id", "item_id", "quantity" })
                if (result->isNull(column)) throw std::runtime_error("cancel delivery null result");
            const uint64_t eventID = result->getUInt64("event_id");
            const uint64_t itemID = result->getUInt64("item_id");
            const uint64_t quantity = result->getUInt64("quantity");
            if (eventID == 0 || itemID == 0 || itemID > std::numeric_limits<uint32_t>::max()
                || quantity == 0 || quantity > std::numeric_limits<uint32_t>::max())
                throw std::runtime_error("cancel delivery value range");
            deliver(eventID, static_cast<uint32_t>(itemID), static_cast<uint32_t>(quantity));
        }
        body.resStatus = static_cast<uint8_t>(status);
    }

    void ParseBazaarClaimResult(IResultReader* result, Core::MsgBazaarClaimResBody& body) {
        body = {};
        if (result == nullptr || !result->next())
            return;
        if (result->isNull("result") || result->isNull("diamond"))
            throw std::runtime_error("claim null result");
        const auto status = result->getInt64("result");
        const auto amount = result->getUInt64("diamond");
        if (status < 0 || status > 4 || (status != 1 && amount != 0))
            throw std::runtime_error("claim invalid result");
        body.resStatus = static_cast<uint8_t>(status);
        body.diamondClaimed = amount;
    }
}
