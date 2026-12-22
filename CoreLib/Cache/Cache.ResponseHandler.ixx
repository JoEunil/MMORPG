module;
#include <cstdint>

export module Core.Cache.ResponseHandler;
import <memory>;

import Core.Interface.IPacket;
import Core.Cache.Message.Types;
import Core.Interface.IMessage;
import Core.Response.Worker.IServerResponseQueue;
import Core.Packet.Writer;
import Core.World.Session.LobbyZone;
import Core.World.Session.Manager;
import Core.World.Runtime.EventRouter.IZoneRequestQueue;

export namespace Core {
    // 정책: 응답을 보내기 전에 세션이 아직 같은 캐릭터로 필드에 있는지 확인하고, 아니면 버린다.
    class CacheResponseHandler {
    public:
        CacheResponseHandler(IServerResponseQueue& responses, PacketWriter& writer, LobbyZone& lobbyZone,
            SessionManager& sessionManager, IZoneRequestQueue& zoneRequests) noexcept
            : lobbyZone(lobbyZone), responses(responses), writer(writer), sessionManager(sessionManager),
              zoneRequests(zoneRequests) {}

        void Process(IMessage* m);

    private:
        LobbyZone& lobbyZone;
        IServerResponseQueue& responses;
        PacketWriter& writer;
        SessionManager& sessionManager;
        IZoneRequestQueue& zoneRequests;

        enum class ResponseScope { Session, FieldSession, FieldCharacter };

        template<typename T>
        using ResponseWriter = std::unique_ptr<IPacket, PacketDeleter>(PacketWriter::*)(const T*);

        template<ResponseScope Scope = ResponseScope::Session, typename T>
        void DispatchResponse(IMessage& msg, uint64_t sessionID, ResponseWriter<T> write);

        bool IsCurrentFieldCharacter(uint64_t sessionID, uint64_t characterID);
        void CharacterStateResponse(uint64_t sessionID, const MsgCharacterStateResBody* body);
        void GoldDepositResponse(uint64_t sessionID, const MsgCurrencyDepositResBody* body);
        void ProfileRenameResponse(uint64_t sessionID, const MsgProfileRenameResBody* body);
    };
}
