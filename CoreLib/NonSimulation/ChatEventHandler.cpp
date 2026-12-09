module;

#include <cstdint>
#include <memory>

module Core.NonSimulation.ChatEventHandler;

import Core.Interface.INetworkSender;
import Core.Packet.PacketWriter;
import Core.CorePerfCollector;
import Core.Packet.PacketConfig;
import Core.Packet.PacketTypes;

namespace Core {
    void ChatEventHandler::Process(const ChatSessionAddEvent& event) {
        m_sessions.AddSession(event.senderSessionID, event.senderChatID, event.senderProfileId);
    }

    void ChatEventHandler::Process(const ChatSessionDeleteEvent& event) {
        if (m_sessions.FindSession(event.senderSessionID))
            m_sessions.DeleteSession(event.senderSessionID);
    }

    void ChatEventHandler::Process(const ChatZoneJoinEvent& event) {
        m_sessions.JoinZone(event.senderSessionID, event.zoneID);
    }

    void ChatEventHandler::Process(const ChatZoneLeaveEvent& event) {
        m_sessions.LeaveZone(event.senderSessionID);
    }

    void ChatEventHandler::Process(const ChatMessageEvent& event) {
        const auto* user = m_sessions.FindSession(event.senderSessionID);
        if (user)
            ProcessChat(event, user->chatID, user->profileId);
    }

    void ChatEventHandler::FlushChatBatches() {
        for (auto& [key, packet] : m_packets) {
            SendPacketGroup(key, packet);
        }

        m_packets.clear();
    }

    void ChatEventHandler::SendWhisper(const ChatMessageEvent& event, uint64_t chatID, uint32_t profileId) {
        auto packet = writer->GetChatWhisperPacket(chatID, profileId, event.message);
        if (!packet)
            return;

        const auto destSession = m_sessions.FindSessionID(event.key.id);
        if (!destSession) {
            return;
        }

        networkSender->SendDataUnique(*destSession, std::move(packet));
        auto senderPacket = writer->GetChatWhisperPacket(chatID, profileId, event.message);
        if (senderPacket) {
            networkSender->SendDataUnique(event.senderSessionID, std::move(senderPacket));
            perfCollector->AddChatSend(2);
        } else {
            perfCollector->AddChatSend(1);
        }
    }

    void ChatEventHandler::SendPacketGroup(ChatDestKey key, std::shared_ptr<IPacket> packet) {
        size_t recipientCount;
        switch (key.scope) {
        case CHAT_SCOPE::Zone: {
            const auto* members = m_sessions.FindZoneMembers(key.id);
            if (!members)
                return;
            for (auto session : *members) {
                networkSender->SendData(session, packet);
            }
            recipientCount = members->size();
            break;
        }
        case CHAT_SCOPE::Global: {
            const auto& sessions = m_sessions.GetSessions();
            for (const auto& [session, user] : sessions) {
                networkSender->SendData(session, packet);
            }
            recipientCount = sessions.size();
            break;
        }
        default:
            return;
        }

        const auto* batch = parseBody<ChatBatchNotifyBody>(packet->GetBuffer());
        perfCollector->AddChatSend(batch->chatCnt * recipientCount);
    }

    void ChatEventHandler::ProcessChat(const ChatMessageEvent& curr, uint64_t chatID, uint32_t profileId) {
        if (curr.key.scope == CHAT_SCOPE::Whisper) {
            SendWhisper(curr, chatID, profileId);
            return;
        }
        if (curr.key.scope == CHAT_SCOPE::Zone && !m_sessions.FindZoneMembers(curr.key.id))
            return;

        AppendToChatBatch(curr, chatID, profileId);
    }

    void ChatEventHandler::AppendToChatBatch(const ChatMessageEvent& curr, uint64_t chatID, uint32_t profileId) {
        auto it = m_packets.find(curr.key);
        if (it != m_packets.end()) {
            uint16_t count = writer->WriteChatBatchPacketField(it->second, chatID, profileId, curr.message);
            if (count == 0 || count == MAX_CHAT_PACKET) {
                SendPacketGroup(it->first, it->second);
                m_packets.erase(it);
            }
            if (count != 0)
                return;
        }

        auto packet = writer->GetInitialChatBatchPacket(curr.key.scope);
        if (packet && writer->WriteChatBatchPacketField(packet, chatID, profileId, curr.message) != 0)
            m_packets.emplace(curr.key, std::move(packet));
    }

}
