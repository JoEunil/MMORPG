module;
#include <cstdint>

export module Core.World.Runtime.Handler;

import Core.Interface.IPacketView;
import Core.World.Runtime.Event;
import Core.World.Runtime.EventRouter.IZoneTransfer;
import Core.World.Session.Manager;
import Core.Packet.Types;
import Core.World.ZoneState;
import Core.Response.Worker.IServerResponseQueue;
import Core.Packet.Writer;
import Core.World.Runtime.EventHandler;
import Core.World.Runtime.EventRouter.IZoneRequestQueue;

export namespace Core {
    class ZoneHandler {
        IServerResponseQueue& responses;
        PacketWriter& writer;
        SessionManager& sessionManager;
        IZoneTransfer& zoneTransfer;
        IZoneRequestQueue& zoneRequests;
        ZoneEventHandler& events;

        void ProcessAction(ZoneState& zone, const ActionRequestBody& action, uint64_t sessionID);
        void ProcessItemUse(ZoneState& zone, IPacketView* packet);
        void ProcessEquipment(ZoneState& zone, IPacketView* packet);
        ParryResponseBody ProcessParry(ZoneState& zone, uint64_t sessionID, const ParryRequestBody& request);

        struct EventVisitor {
            ZoneHandler& handler;
            ZoneState& zone;

            size_t operator()(const ZonePacketEvent& event) const;
            size_t operator()(const ZoneTransferEvent& event) const;
            size_t operator()(const ZoneTransferRejectedEvent& event) const;
            size_t operator()(const ZoneProfileVersionEvent& event) const;
            size_t operator()(const ZoneBootstrapEvent& event) const;
            size_t operator()(const ZoneLobbyEntryEvent& event) const;
            size_t operator()(const ZoneRespawnEvent& event) const;
        };

      public:
        ZoneHandler(SessionManager& sessionManager, IServerResponseQueue& responses, PacketWriter& writer,
            IZoneTransfer& zoneTransfer, IZoneRequestQueue& zoneRequests, ZoneEventHandler& events)
            : responses(responses), writer(writer), sessionManager(sessionManager), zoneTransfer(zoneTransfer),
              zoneRequests(zoneRequests), events(events) {}

        size_t ProcessEvent(ZoneState& zone, ZoneEvent& event);
        void SaveRemainingCharacters(ZoneState& zone);
        void Process(ZoneState& zone, IPacketView* p);
        void ProcessDisconnect(ZoneState& zone, const ZoneDisconnectEvent& request);

    };
}
