module;

export module Cache.Bazaar.Registration;
import <functional>;
import Core.Interface.IItemData;
import Cache.Storage.Inventory;
import Cache.Storage.Currency;
import Cache.DB.IWorker;
import Cache.DB.Config;
import Cache.DB.Connection;
export import :Operation;

export namespace Cache {
    // 정책: 판매 등록은 아이템·수수료(Gold) 차감 후 비동기 DB 등록으로 처리한다.
    class BazaarRegistration {
        CacheStorageInventory& inventory;
        CacheStorageCurrency& currency;
        IDBWorker<DBConnectionBazaar>& worker;
        const Core::IItemData& itemTable;

    public:
        BazaarRegistration(CacheStorageInventory& items, CacheStorageCurrency& gold, IDBWorker<DBConnectionBazaar>& dbWorker, const Core::IItemData& itemTable)
            : inventory(items), currency(gold), worker(dbWorker), itemTable(itemTable) {}

        using Completion = std::function<void(BazaarRegistrationStatus)>;
        void Register(BazaarRegistrationRequest request, Completion completed);
    };
}
