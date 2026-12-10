module;
#include <cstdint>

export module Core.Cache.CacheResponseHandler;
import <memory>;
import Core.Initializer;

import Core.Interface.IPacket;
import Core.Cache.MessageTypes;
import Core.LoggerGlobal;
import Core.Interface.IMessage;
import Core.Response.ServerResponseWorker.IServerResponseQueue;
import Core.Packet.PacketWriter;
import Core.World.Session.LobbyZone;
import Core.World.Session.SessionManager;
import Core.World.Runtime.ZoneEventRouter.IZoneRequestQueue;

export namespace Core {
    class CacheResponseHandler {
        // 캐시 or db 요청 결과 처리
        LobbyZone* lobbyZone = nullptr;
        IServerResponseQueue* responses = nullptr;
        PacketWriter* writer = nullptr;
        SessionManager* sessionManager = nullptr;
        IZoneRequestQueue* zoneRequests = nullptr;
        void Initialize(IServerResponseQueue& responseQueue, PacketWriter& packetWriter, LobbyZone* lo, SessionManager* s, IZoneRequestQueue& requests) noexcept {
            responses = &responseQueue;
            writer = &packetWriter;
            lobbyZone = lo;
            sessionManager = s;
            zoneRequests = &requests;
        }
        bool IsReady() const {
            if (writer == nullptr) {
                sysLogger->LogError("CacheResponseHandler", "packet writer not initialized", {{"func", __func__}});
                return false;
            }
            if (responses == nullptr) {
                sysLogger->LogError("CacheResponseHandler", "response queue not initialized", {{"func", __func__}});
                return false;
            }
            if (zoneRequests == nullptr) {
                sysLogger->LogError("CacheResponseHandler", "zone request queue not initialized", {{"func", __func__}});
                return false;
            }
            if (sessionManager == nullptr) {
                sysLogger->LogError("CacheResponseHandler", "session manager not initialized", {{"func", __func__}});
                return false;
            }
            if (lobbyZone == nullptr) {
                sysLogger->LogError("CacheResponseHandler", "lobby zone not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }

        enum class ResponseScope { Session, FieldSession, FieldCharacter };

        template<typename T>
        using ResponseWriter = std::unique_ptr<IPacket, PacketDeleter>(PacketWriter::*)(const T*);

        template<ResponseScope Scope = ResponseScope::Session, typename T>
        void DispatchResponse(IMessage& msg, uint64_t sessionID, ResponseWriter<T> write);

        bool IsCurrentFieldCharacter(uint64_t sessionID, uint64_t characterID);
        void CharacterStateResponse(uint64_t sessionID, const MsgCharacterStateResBody* body);
        void GoldDepositResponse(uint64_t sessionID, const MsgCurrencyDepositResBody* body);
        void ProfileRenameResponse(uint64_t sessionID, const MsgProfileRenameResBody* body);


        friend class Initializer;
    public:
        void Process(IMessage* m);
    };
}
