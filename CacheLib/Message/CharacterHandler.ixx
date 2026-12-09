export module Cache.CharacterHandler;
import Cache.Initializer.Declaration;
import Cache.ResponseSender;
import Cache.Storage.Inventory;
import Cache.ProfileCache;
import Cache.DB.Config;
import Cache.DB.Worker;
import Cache.DB.IResultReader;
export import Core.Cache.MessageTypes;
export import Core.Interface.IMessagePool;
export import Core.LoggerGlobal;

export namespace Cache {

    class CharacterHandler {
        CacheResponseSender* responses = nullptr;
        DBWorker<DBConnectionGame>* dbWorkerGame = nullptr;
        CacheStorageInventory* cache_inventory = nullptr;
        ProfileCache* cache_profile = nullptr;

        static Core::MsgCharacterListResBody ReadCharacterList(IResultReader* result);

        void Initialize(CacheResponseSender* sender, DBWorker<DBConnectionGame>* worker,
            CacheStorageInventory* inventory, ProfileCache* profile) {
            responses = sender;
            dbWorkerGame = worker;
            cache_inventory = inventory;
            cache_profile = profile;
        }
        bool IsReady() const {
            if (!responses || !dbWorkerGame || !cache_inventory || !cache_profile) {
                Core::sysLogger->LogError("CharacterHandler", "dependencies not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        friend class Initializer;
    public:
        void List(uint64_t sessionID, Core::MsgCharacterListReqBody request);
        void LoadState(uint64_t sessionID, Core::MsgCharacterStateReqBody request);
        // Preserve the original request bytes for persistence-queue rejection logs.
        void SaveState(Core::ScopedMessage msg);
        void RenameProfile(uint64_t sessionID, Core::MsgProfileRenameBody request);
    };
}
