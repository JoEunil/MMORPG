module;

#include <cstdint>

export module Cache.Handler.Character;
import Cache.Message.ResponseSender;
import Cache.Storage.Inventory;
import Cache.Profile;
import Cache.DB.Config;
import Cache.DB.IWorker;
import Cache.DB.IResultReader;
import Core.Cache.Message.Types;
import Core.Interface.IMessagePool;
import Core.LoggerGlobal;

export namespace Cache {

    class CharacterHandler {
        CacheResponseSender& responses;
        IDBWorker<DBConnectionGame>& dbWorkerGame;
        CacheStorageInventory& cache_inventory;
        ProfileCache& cache_profile;

        static Core::MsgCharacterListResBody ReadCharacterList(IResultReader* result);

    public:
        CharacterHandler(CacheResponseSender& sender, IDBWorker<DBConnectionGame>& worker,
            CacheStorageInventory& inventory, ProfileCache& profile)
            : responses(sender), dbWorkerGame(worker), cache_inventory(inventory), cache_profile(profile) {
        }
        void List(uint64_t sessionID, Core::MsgCharacterListReqBody request);
        void LoadState(uint64_t sessionID, Core::MsgCharacterStateReqBody request);
        // Preserve the original request bytes for persistence-queue rejection logs.
        void SaveState(Core::ScopedMessage msg);
        void RenameProfile(uint64_t sessionID, Core::MsgProfileRenameBody request);
    };
}
