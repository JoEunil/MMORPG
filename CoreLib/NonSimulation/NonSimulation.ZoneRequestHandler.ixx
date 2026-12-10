module;
#include <cstdint>

export module Core.NonSimulation.ZoneRequestHandler;
import <memory>;
import Core.Initializer;

import Core.Interface.IPacketView;
import Core.LoggerGlobal;
import Core.Response.ServerResponseWorker.IServerResponseQueue;
import Core.World.Runtime.ZoneEventRouter.IZonePacketQueue;
import Core.World.Runtime.ZoneEventRouter.IZoneRequestQueue;
import Core.World.Session.LobbyZone;
import Core.Packet.PacketWriter;
import Core.World.Session.SessionManager;

export namespace Core {
    class ZoneRequestHandler {
        IServerResponseQueue* responses = nullptr;
        PacketWriter* writer = nullptr;
        SessionManager* sessionManager = nullptr;
        LobbyZone* lobbyZone = nullptr;
        IZonePacketQueue* zonePackets = nullptr;
        IZoneRequestQueue* zoneRequests = nullptr;

        void Initialize(IServerResponseQueue* responsesValue, PacketWriter* writerValue,
            SessionManager* sessionManagerValue, LobbyZone* lobbyZoneValue, IZonePacketQueue* zonePacketsValue,
            IZoneRequestQueue* zoneRequestsValue) {
            responses = responsesValue;
            writer = writerValue;
            sessionManager = sessionManagerValue;
            lobbyZone = lobbyZoneValue;
            zonePackets = zonePacketsValue;
            zoneRequests = zoneRequestsValue;
        }
        bool IsReady() const {
            if (responses == nullptr) {
                sysLogger->LogError("ZoneRequestHandler", "responses not initialized", {{"func", __func__}});
                return false;
            }
            if (writer == nullptr) {
                sysLogger->LogError("ZoneRequestHandler", "writer not initialized", {{"func", __func__}});
                return false;
            }
            if (sessionManager == nullptr) {
                sysLogger->LogError("ZoneRequestHandler", "sessionManager not initialized", {{"func", __func__}});
                return false;
            }
            if (lobbyZone == nullptr) {
                sysLogger->LogError("ZoneRequestHandler", "lobbyZone not initialized", {{"func", __func__}});
                return false;
            }
            if (zonePackets == nullptr) {
                sysLogger->LogError("ZoneRequestHandler", "zonePackets not initialized", {{"func", __func__}});
                return false;
            }
            if (zoneRequests == nullptr) {
                sysLogger->LogError("ZoneRequestHandler", "zoneRequests not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        friend class Initializer;

    public:
        void ZoneChange(IPacketView* p);
        void RespawnToTown(IPacketView* p);
        void ForwardZoneRequest(std::unique_ptr<IPacketView, PacketViewDeleter> packet);
        void Resync(IPacketView* p);
    };
}
