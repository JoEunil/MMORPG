module;

#include <cstdint>

export module Cache.Handler.Inventory;
import Cache.Message.ResponseSender;
import Cache.Storage.Inventory;
import Core.Cache.Message.Types;
import Core.LoggerGlobal;

export namespace Cache {

    class InventoryHandler {
        CacheResponseSender& responses;
        CacheStorageInventory& cache_inventory;

    public:
        InventoryHandler(CacheResponseSender& sender, CacheStorageInventory& inventory)
            : responses(sender), cache_inventory(inventory) {
        }
        void Request(uint64_t sessionID, Core::MsgInventoryReqBody request);
        void Update(uint64_t sessionID, Core::MsgInventoryUpdateBody request);
    };
}
