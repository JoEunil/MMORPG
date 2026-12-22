module;
#include <cstdint>

export module Core.World.Runtime.EventHandler;
import <memory>;

import Core.World.Runtime.Event;
import Core.World.ZoneState;
import Core.World.Session.Manager;
import Core.World.Session.LobbyZone;
import Core.World.Runtime.EventRouter.IZoneTransfer;
import Core.Cache.CommandSender;
import Core.Response.Worker.IServerResponseQueue;
import Core.Packet.Writer;
import Core.World.Session.ZoneChangeResult;
import Core.World.Runtime.EventRouter.IZoneRequestQueue;
import Core.World.Session.ZoneTransfer;

export namespace Core {
    class ZoneEventHandler {
    public:
        ZoneEventHandler(SessionManager& sessionManager, LobbyZone& lobbyZone, IZoneTransfer& zoneTransfer,
            IZoneRequestQueue& zoneRequests, const CacheCommandSender& cacheCommands,
            IServerResponseQueue& responses, PacketWriter& writer)
            : sessionManager(sessionManager), lobbyZone(lobbyZone), zoneTransfer(zoneTransfer),
              zoneRequests(zoneRequests), cacheCommands(cacheCommands), responses(responses), writer(writer) {}

        void ProcessLobbyEntry(ZoneState& zone, const ZoneLobbyEntryEvent& request);
        void ProcessRespawn(ZoneState& zone, const ZoneRespawnEvent& request);
        void ProcessZoneTransfer(ZoneState& zone, const std::shared_ptr<ZoneTransfer>& transfer, bool returning);
        void ApplyProfileVersion(ZoneState& zone, const ProfileVersionUpdate& update);
        void ProcessDisconnect(ZoneState& zone, const ZoneDisconnectEvent& request);
        void ProcessBootstrap(ZoneState& zone, const ZoneBootstrapEvent& request);
        void SaveRemainingCharacters(ZoneState& zone);

    private:
        SessionManager& sessionManager;
        LobbyZone& lobbyZone;
        IZoneTransfer& zoneTransfer;
        IZoneRequestQueue& zoneRequests;
        const CacheCommandSender& cacheCommands;
        IServerResponseQueue& responses;
        PacketWriter& writer;

        void SendZoneChangeFailed(uint64_t sessionID);
        void SendZoneChange(uint64_t sessionID, const ZoneChangeResult& transition);
    };
}
