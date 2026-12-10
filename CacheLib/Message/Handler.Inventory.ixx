module;

#include <cstdint>

export module Cache.Handler.Inventory;
import Cache.Initializer;
import Cache.Message.ResponseSender;
import Cache.Storage.Inventory;
import Core.Cache.Message.Types;
import Core.LoggerGlobal;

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
