module;
#include <cstdint>

export module Core.World.Runtime.ZoneEventHandler;
import <memory>;
import Core.Initializer;

import Core.World.Runtime.ZoneEvent;
import Core.LoggerGlobal;
import Core.World.ZoneState;
import Core.World.Session.SessionManager;
import Core.World.Session.LobbyZone;
import Core.World.Runtime.ZoneEventRouter.IZoneTransfer;
import Core.Cache.CacheCommandSender;
import Core.Response.ServerResponseWorker.IServerResponseQueue;
import Core.Packet.PacketWriter;
import Core.World.Session.ZoneChangeResult;
import Core.World.Runtime.ZoneEventRouter.IZoneRequestQueue;
import Core.World.Session.ZoneTransfer;

export namespace Core {
    class ZoneEventHandler {
        SessionManager* sessionManager = nullptr;
        LobbyZone* lobbyZone = nullptr;
        IZoneTransfer* zoneTransfer = nullptr;
        IZoneRequestQueue* zoneRequests = nullptr;
        const CacheCommandSender* cacheCommands = nullptr;
        IServerResponseQueue* responses = nullptr;
        PacketWriter* writer = nullptr;

        void Initialize(SessionManager& sessions, LobbyZone& lobby, IZoneTransfer& transfer,
            IZoneRequestQueue& requests, const CacheCommandSender& commands,
            IServerResponseQueue& responseQueue, PacketWriter& packetWriter) {
            sessionManager = &sessions;
            lobbyZone = &lobby;
            zoneTransfer = &transfer;
            zoneRequests = &requests;
            cacheCommands = &commands;
            responses = &responseQueue;
            writer = &packetWriter;
        }
        bool IsReady() const {
            if (sessionManager == nullptr) {
                sysLogger->LogError("ZoneEventHandler", "session manager not initialized", {{"func", __func__}});
                return false;
            }
            if (lobbyZone == nullptr) {
                sysLogger->LogError("ZoneEventHandler", "lobby zone not initialized", {{"func", __func__}});
                return false;
            }
            if (zoneTransfer == nullptr) {
                sysLogger->LogError("ZoneEventHandler", "zone transfer not initialized", {{"func", __func__}});
                return false;
            }
            if (zoneRequests == nullptr) {
                sysLogger->LogError("ZoneEventHandler", "zone request queue not initialized", {{"func", __func__}});
                return false;
            }
            if (cacheCommands == nullptr) {
                sysLogger->LogError("ZoneEventHandler", "cache command sender not initialized", {{"func", __func__}});
                return false;
            }
            if (responses == nullptr) {
                sysLogger->LogError("ZoneEventHandler", "response queue not initialized", {{"func", __func__}});
                return false;
            }
            if (writer == nullptr) {
                sysLogger->LogError("ZoneEventHandler", "packet writer not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        friend class Initializer;
        void SendZoneChangeFailed(uint64_t sessionID);
        void SendZoneChange(uint64_t sessionID, const ZoneChangeResult& transition);
    public:
        void ProcessLobbyEntry(ZoneState& zone, const ZoneLobbyEntryEvent& request);
        void ProcessRespawn(ZoneState& zone, const ZoneRespawnEvent& request);
        void ProcessZoneTransfer(ZoneState& zone, const std::shared_ptr<ZoneTransfer>& transfer, bool returning);
        void ApplyProfileVersion(ZoneState& zone, const ProfileVersionUpdate& update);
        void ProcessDisconnect(ZoneState& zone, const ZoneDisconnectEvent& request);
        void ProcessBootstrap(ZoneState& zone, const ZoneBootstrapEvent& request);
        void SaveRemainingCharacters(ZoneState& zone);
    };
}
