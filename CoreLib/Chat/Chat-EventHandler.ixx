module;

export module Core.Chat:EventHandler;
import <memory>;
import <unordered_map>;

import Core.Chat.Event;
import :SessionManager;
import Core.Interface.IPacket;
import Core.LoggerGlobal;
import Core.Interface.INetworkSender;
import Core.Packet.Writer;
import Core.PerfCollector;

namespace Core {
    // 정책: 같은 범위의 메시지는 배치 주기 동안 모아 패킷 하나로 보낸다.
    class ChatEventHandler {
    public:
        ChatEventHandler(INetworkSender& sender, PacketWriter& writer, CorePerfCollector& perfCollector)
            : writer(writer), networkSender(sender), perfCollector(perfCollector) {
            m_packets.reserve(100);
        }

        void Process(const ChatSessionAddEvent& event);
        void Process(const ChatSessionDeleteEvent& event);
        void Process(const ChatZoneJoinEvent& event);
        void Process(const ChatZoneLeaveEvent& event);
        void Process(const ChatMessageEvent& event);
        void FlushChatBatches();

    private:
        struct ChatDestKeyHash {
            std::size_t operator()(const ChatDestKey& key) const noexcept {
                std::size_t h1 = std::hash<int>()(static_cast<int>(key.scope));
                std::size_t h2 = std::hash<uint64_t>()(key.id);
                // scope는 값의 범위가 작아서, 상위 8비트로 옮겨 id 해시와 겹치지 않게 한다.
                return (h1 << 56) ^ h2;
            }
        };

        ChatSessionManager m_sessions;
        std::unordered_map<ChatDestKey, std::shared_ptr<IPacket>, ChatDestKeyHash> m_packets;
        PacketWriter& writer;
        INetworkSender& networkSender;
        CorePerfCollector& perfCollector;

        void SendWhisper(const ChatMessageEvent& event, uint64_t chatID, uint32_t profileId);
        void SendPacketGroup(ChatDestKey key, std::shared_ptr<IPacket> packet);
        void ProcessChat(const ChatMessageEvent& event, uint64_t chatID, uint32_t profileId);
        void AppendToChatBatch(const ChatMessageEvent& event, uint64_t chatID, uint32_t profileId);
    };
}
