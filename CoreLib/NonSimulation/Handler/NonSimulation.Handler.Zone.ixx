module;
#include <cstdint>

export module Core.NonSimulation.Handler.Zone;
import <memory>;

import Core.Interface.IPacketView;
import Core.Response.Worker.IServerResponseQueue;
import Core.World.Runtime.EventRouter.IZonePacketQueue;
import Core.World.Runtime.EventRouter.IZoneRequestQueue;
import Core.World.Session.LobbyZone;
import Core.Packet.Writer;
import Core.World.Session.Manager;

export namespace Core {
    class ZoneRequestHandler {
    public:
        ZoneRequestHandler(IServerResponseQueue& responses, PacketWriter& writer, SessionManager& sessionManager,
            LobbyZone& lobbyZone, IZonePacketQueue& zonePackets, IZoneRequestQueue& zoneRequests)
            : responses(responses), writer(writer), sessionManager(sessionManager), lobbyZone(lobbyZone),
              zonePackets(zonePackets), zoneRequests(zoneRequests) {}

        void ZoneChange(IPacketView* p);
        void RespawnToTown(IPacketView* p);
        void ForwardZoneRequest(std::unique_ptr<IPacketView, PacketViewDeleter> packet);
        void Resync(IPacketView* p);

    private:
        IServerResponseQueue& responses;
        PacketWriter& writer;
        SessionManager& sessionManager;
        LobbyZone& lobbyZone;
        IZonePacketQueue& zonePackets;
        IZoneRequestQueue& zoneRequests;
    };
}
