module;
#include <cstdint>

export module Core.NonSimulation.Handler.PlayerData;
import <memory>;

import Core.Interface.IPacketView;
import Core.Cache.CommandSender;
import Core.Interface.IProfileCache;
import Core.Response.Worker.IServerResponseQueue;
import Core.Packet.Writer;
import Core.World.Session.Manager;

export namespace Core {
    class PlayerDataRequestHandler {
        IServerResponseQueue& responses;
        PacketWriter& writer;
        const CacheCommandSender& cacheCommands;
        SessionManager& sessionManager;
        IProfileCache* const profileCache;

    public:
        PlayerDataRequestHandler(IServerResponseQueue& responses, PacketWriter& writer,
            const CacheCommandSender& cacheCommands, SessionManager& sessionManager,
            IProfileCache* profileCache)
            : responses(responses), writer(writer), cacheCommands(cacheCommands), sessionManager(sessionManager),
              profileCache(profileCache) {}

        void RequestProfileRename(uint64_t sessionID, uint32_t profileId, const char* name, uint16_t nameLen);
        void GetInventory(IPacketView* p);
        void WalletRequest(IPacketView* p);
        // false requests disconnect through the caller's event dispatcher.
        bool GetProfileBatch(IPacketView* p);
    };
}
