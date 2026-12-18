module;

#include <cstdint>

export module Cache.Bazaar.Registration;
import <functional>;
import Core.Interface.IItemData;
import Cache.Storage.Inventory;
import Cache.Storage.Currency;
import Cache.DB.IWorker;
import Cache.DB.Config;
import Core.LoggerGlobal;

export namespace Cache {

    struct BazaarRegistrationRequest {
        uint64_t characterID;
        uint16_t quantity;
        uint64_t price;
        uint8_t inventorySlot;
    };

    enum class BazaarRegistrationStatus : uint8_t {
        Failed = 0,
        Success = 1,
        InventoryRejected = 2,
        CurrencyRejected = 3,
        InvalidRequest = 4,
        Unknown = 5
    };

    class BazaarRegistration {
        class Operation;

        CacheStorageInventory& inventory;
        CacheStorageCurrency& currency;
        IDBWorker<DBConnectionBazaar>& worker;
        const Core::IItemData& itemTable;

    public:
        BazaarRegistration(CacheStorageInventory& items, CacheStorageCurrency& gold, IDBWorker<DBConnectionBazaar>& dbWorker,
            const Core::IItemData& itemTable)
            : inventory(items), currency(gold), worker(dbWorker), itemTable(itemTable) {}
        using Completion = std::function<void(BazaarRegistrationStatus)>;

        void Register(BazaarRegistrationRequest request, Completion completed);
    };
}
