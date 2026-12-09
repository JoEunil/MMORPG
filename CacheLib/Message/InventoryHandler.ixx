module;

#include <cstdint>

export module Cache.InventoryHandler;
import Cache.Initializer.Declaration;
import Cache.ResponseSender;
import Cache.Storage.Inventory;
export import Core.Cache.MessageTypes;
export import Core.LoggerGlobal;

export namespace Cache {

    class InventoryHandler {
        CacheResponseSender* responses = nullptr;
        CacheStorageInventory* cache_inventory = nullptr;

        void Initialize(CacheResponseSender* sender, CacheStorageInventory* dependency) {
            responses = sender;
            cache_inventory = dependency;
        }
        bool IsReady() const {
            if (!responses || !cache_inventory) {
                Core::sysLogger->LogError("InventoryHandler", "dependencies not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        friend class Initializer;
    public:
        void Request(uint64_t sessionID, Core::MsgInventoryReqBody request);
        void Update(uint64_t sessionID, Core::MsgInventoryUpdateBody request);
    };
}
