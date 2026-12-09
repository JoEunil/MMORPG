module;

#include <cstdint>
#include <functional>

export module Cache.Bazaar.Registration;
import Cache.Initializer.Declaration;
import Cache.Storage.Inventory;
import Cache.Storage.Currency;
import Cache.DB.Worker;
import Cache.DB.Config;
export import Core.LoggerGlobal;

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

        CacheStorageInventory* inventory = nullptr;
        CacheStorageCurrency* currency = nullptr;
        DBWorker<DBConnectionBazaar>* worker = nullptr;

        void Initialize(CacheStorageInventory* items, CacheStorageCurrency* gold,
            DBWorker<DBConnectionBazaar>* dbWorker) {
            inventory = items;
            currency = gold;
            worker = dbWorker;
        }

        bool IsReady() const {
            if (inventory == nullptr) {
                Core::sysLogger->LogError("BazaarRegistration", "inventory not initialized", {{"func", __func__}});
                return false;
            }
            if (currency == nullptr) {
                Core::sysLogger->LogError("BazaarRegistration", "currency not initialized", {{"func", __func__}});
                return false;
            }
            if (worker == nullptr) {
                Core::sysLogger->LogError("BazaarRegistration", "DB worker not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }

        friend class Initializer;

    public:
        using Completion = std::function<void(BazaarRegistrationStatus)>;

        void Register(BazaarRegistrationRequest request, Completion completed);
    };
}
