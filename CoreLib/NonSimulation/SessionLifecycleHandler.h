#pragma once

#include <cstdint>
#include <memory>
#include "../LoggerGlobal.h"

namespace Core {
    class SessionManager;
    class LobbyZone;
    class IZoneRequestQueue;
    class CacheCommandSender;
    class IServerResponseQueue;
    class PacketWriter;
    struct ZoneTransfer;

    class SessionLifecycleHandler {
        SessionManager* sessionManager = nullptr;
        LobbyZone* lobbyZone = nullptr;
        IZoneRequestQueue* zoneRequests = nullptr;
        const CacheCommandSender* cacheCommands = nullptr;
        IServerResponseQueue* responses = nullptr;
        PacketWriter* writer = nullptr;

        void Initialize(SessionManager& sessions, LobbyZone& lobby, IZoneRequestQueue& requests,
            const CacheCommandSender& commands, IServerResponseQueue& responseQueue, PacketWriter& packetWriter) {
            sessionManager = &sessions;
            lobbyZone = &lobby;
            zoneRequests = &requests;
            cacheCommands = &commands;
            responses = &responseQueue;
            writer = &packetWriter;
        }
        bool IsReady() const {
            if (sessionManager == nullptr) {
                sysLogger->LogError("SessionLifecycleHandler", "session manager not initialized", {{"func", __func__}});
                return false;
            }
            if (lobbyZone == nullptr) {
                sysLogger->LogError("SessionLifecycleHandler", "lobby zone not initialized", {{"func", __func__}});
                return false;
            }
            if (zoneRequests == nullptr) {
                sysLogger->LogError("SessionLifecycleHandler", "zone request queue not initialized", {{"func", __func__}});
                return false;
            }
            if (cacheCommands == nullptr) {
                sysLogger->LogError("SessionLifecycleHandler", "cache command sender not initialized", {{"func", __func__}});
                return false;
            }
            if (responses == nullptr) {
                sysLogger->LogError("SessionLifecycleHandler", "response queue not initialized", {{"func", __func__}});
                return false;
            }
            if (writer == nullptr) {
                sysLogger->LogError("SessionLifecycleHandler", "packet writer not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        friend class Initializer;
    public:
        void Disconnect(uint64_t sessionID);
        void ReturnToLobby(const std::shared_ptr<ZoneTransfer>& transfer);
    };
}
