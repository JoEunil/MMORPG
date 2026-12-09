module;
#include <cstdint>

export module Core.World.Runtime.ZoneHandler;
import Core.Initializer;

import Core.World.WorldConfig;
import Core.Interface.IPacketView;
import Core.World.Runtime.ZoneEvent;
import Core.World.Interface.IZoneTransfer;
import Core.World.Session.SessionManager;
import Core.Packet.PacketTypes;
import Core.World.ZoneState;
import Core.Response.Interface.IServerResponseQueue;
import Core.Packet.PacketWriter;
import Core.World.Runtime.ZoneEventHandler;
import Core.LoggerGlobal;
import Core.World.Interface.IZoneRequestQueue;

export namespace Core {
    class ZoneHandler {
        IServerResponseQueue* responses = nullptr;
        PacketWriter* writer = nullptr;
        SessionManager* sessionManager = nullptr;
        IZoneTransfer* zoneTransfer = nullptr;
        IZoneRequestQueue* zoneRequests = nullptr;
        ZoneEventHandler* events = nullptr;

        void Initialize(SessionManager* m, IServerResponseQueue& responseQueue, PacketWriter& packetWriter, IZoneTransfer& transfer, IZoneRequestQueue& requests, ZoneEventHandler& eventHandler) {
            sessionManager = m;
            responses = &responseQueue;
            writer = &packetWriter;
            zoneTransfer = &transfer;
            zoneRequests = &requests;
            events = &eventHandler;
        }

        bool IsReady() const {
            if (sessionManager == nullptr) {
                sysLogger->LogError("ZoneHandler", "sessionManager not initialized", {{"func", __func__}});
                return false;
            }
            if (writer == nullptr) {
                sysLogger->LogError("ZoneHandler", "packet writer not initialized", {{"func", __func__}});
                return false;
            }
            if (responses == nullptr) {
                sysLogger->LogError("ZoneHandler", "response queue not initialized", {{"func", __func__}});
                return false;
            }
            if (zoneRequests == nullptr) {
                sysLogger->LogError("ZoneHandler", "zone request queue not initialized", {{"func", __func__}});
                return false;
            }
            if (zoneTransfer == nullptr) {
                sysLogger->LogError("ZoneHandler", "zone transfer not initialized", {{"func", __func__}});
                return false;
            }
            if (events == nullptr) {
                sysLogger->LogError("ZoneHandler", "zone event handler not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }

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
            size_t operator()(const ZoneDisconnectEvent& event) const;
        };

        friend class Initializer;

      public:
        size_t ProcessEvent(ZoneState& zone, ZoneEvent& event);
        void SaveRemainingCharacters(ZoneState& zone);
        void Process(ZoneState& zone, IPacketView* p);
        void ProcessDisconnect(ZoneState& zone, const ZoneDisconnectEvent& request);

    };
}
