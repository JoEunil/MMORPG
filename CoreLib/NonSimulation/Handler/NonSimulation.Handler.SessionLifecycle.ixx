module;
#include <cstdint>

export module Core.NonSimulation.Handler.SessionLifecycle;
import <memory>;

import Core.World.Session.Manager;
import Core.World.Session.LobbyZone;
import Core.World.Runtime.EventRouter.IZoneRequestQueue;
import Core.Cache.CommandSender;
import Core.Response.Worker.IServerResponseQueue;
import Core.Packet.Writer;
import Core.World.Session.ZoneTransfer;

export namespace Core {
    class SessionLifecycleHandler {
    public:
        SessionLifecycleHandler(SessionManager& sessionManager, LobbyZone& lobbyZone, IZoneRequestQueue& zoneRequests,
            const CacheCommandSender& cacheCommands, IServerResponseQueue& responses,
            PacketWriter& writer)
            : sessionManager(sessionManager), lobbyZone(lobbyZone), zoneRequests(zoneRequests),
              cacheCommands(cacheCommands), responses(responses), writer(writer) {}

        void Disconnect(uint64_t sessionID);
        void ReturnToLobby(const std::shared_ptr<ZoneTransfer>& transfer);

    private:
        SessionManager& sessionManager;
        LobbyZone& lobbyZone;
        IZoneRequestQueue& zoneRequests;
        const CacheCommandSender& cacheCommands;
        IServerResponseQueue& responses;
        PacketWriter& writer;
    };
}
