module;
#include <memory>
#include <unordered_map>

export module Core.NonSimulation.ChatEventHandler;

export import Core.NonSimulation.ChatEvent;
export import Core.NonSimulation.ChatSessionManager;
export import Core.Interface.IPacket;
export import Core.LoggerGlobal;
import Core.Interface.INetworkSender;
import Core.Packet.PacketWriter;
import Core.CorePerfCollector;

export namespace Core {
    class ChatEventHandler {
        struct ChatDestKeyHash {
            // custom sturct라서 keyHash는 필요
            std::size_t operator()(const ChatDestKey& key) const noexcept {
                std::size_t h1 = std::hash<int>()(static_cast<int>(key.scope));
                std::size_t h2 = std::hash<uint64_t>()(key.id);
                return (h1 << 56) ^ h2;
                // scope가 값이 너무 작은 범위라서 해시 충돌 피하기 위해 최상위 8비트로 shift 후 xor
            }
        };

        ChatSessionManager m_sessions;
        std::unordered_map<ChatDestKey, std::shared_ptr<IPacket>, ChatDestKeyHash> m_packets;
        PacketWriter* writer = nullptr;
        INetworkSender* networkSender = nullptr;
        CorePerfCollector* perfCollector = nullptr;

        void SendWhisper(const ChatMessageEvent& event, uint64_t chatID, uint32_t profileId);
        void SendPacketGroup(ChatDestKey key, std::shared_ptr<IPacket> packet);
        void ProcessChat(const ChatMessageEvent& event, uint64_t chatID, uint32_t profileId);
        void AppendToChatBatch(const ChatMessageEvent& event, uint64_t chatID, uint32_t profileId);

    public:
        void Initialize(INetworkSender* sender, PacketWriter* w, CorePerfCollector* p) {
            networkSender = sender;
            writer = w;
            perfCollector = p;
            m_packets.reserve(100);
        }

        bool IsReady() const {
            if (networkSender == nullptr) {
                sysLogger->LogError("ChatEventHandler", "network sender not initialized", {{"func", __func__}});
                return false;
            }
            if (writer == nullptr) {
                sysLogger->LogError("ChatEventHandler", "writer not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }

        void Process(const ChatSessionAddEvent& event);
        void Process(const ChatSessionDeleteEvent& event);
        void Process(const ChatZoneJoinEvent& event);
        void Process(const ChatZoneLeaveEvent& event);
        void Process(const ChatMessageEvent& event);
        void FlushChatBatches();
    };
}
