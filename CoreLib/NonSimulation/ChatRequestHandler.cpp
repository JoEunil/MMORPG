module;
#include <cstddef>
#include <string>
#include <utility>
#include <cstdint>

module Core.NonSimulation.ChatRequestHandler;

import Core.Packet.PacketTypes;
import Core.World.Session.SessionManager;
import Core.NonSimulation.ChatThreadPool;
import Core.NonSimulation.ChatEvent;

namespace Core {
    bool ChatRequestHandler::Chat(IPacketView* p) {
        auto body = parseBody<ChatRequestBody>(p->GetPtr());
        std::byte* startPtr = p->GetPtr() + sizeof(PacketStruct<ChatRequestBody>);
        auto session = p->GetSessionID();
        auto zoneID = sessionManager->GetZoneID(session);
        ChatMessageEvent event{};
        event.senderSessionID = session;
        event.key.scope = body->scope;
        switch (body->scope) {
        case CHAT_SCOPE::Whisper:
            event.key.id = body->targetChatID;
            break;
        case CHAT_SCOPE::Zone:
            event.key.id = static_cast<uint64_t>(zoneID);
        }
        if (p->GetLength() < sizeof(PacketStruct<ChatRequestBody>) + body->messageLength) {
            errorLogger->LogError("ChatRequestHandler", "message length invalid", {{"func", __func__}, {"session", session}, {"messageLength", body->messageLength}});
            return false;
        }
        event.message = std::string(reinterpret_cast<char*>(startPtr), body->messageLength);
        ChatEvent queued = std::move(event);
        chat->EnqueueChat(queued);
            return true;
    }
}
