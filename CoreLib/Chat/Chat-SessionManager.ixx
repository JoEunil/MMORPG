module;
#include <cstdint>

export module Core.Chat:SessionManager;
import <optional>;
import <set>;
import <unordered_map>;
import <vector>;

namespace Core {
    struct ChatUserInfo {
        uint64_t chatID;
        uint32_t profileId;
        uint16_t zoneID = 0;
    };

    // 동기화: 채팅 워커만 접근한다. SessionManager와 별개로 채팅 이벤트로만 갱신한다.
    class ChatSessionManager {
    public:
        ChatSessionManager();
        ChatSessionManager(const ChatSessionManager&) = delete;
        ChatSessionManager& operator=(const ChatSessionManager&) = delete;
        void AddSession(uint64_t sessionID, uint64_t chatID, uint32_t profileId);
        void DeleteSession(uint64_t sessionID);
        void JoinZone(uint64_t sessionID, uint16_t zoneID);
        void LeaveZone(uint64_t sessionID);

        const ChatUserInfo* FindSession(uint64_t sessionID) const;
        std::optional<uint64_t> FindSessionID(uint64_t chatID) const;
        const std::set<uint64_t>* FindZoneMembers(uint64_t zoneID) const;

        const std::unordered_map<uint64_t, ChatUserInfo>& GetSessions() const {
            return m_sessionChatIdMap;
        }

    private:
        std::unordered_map<uint64_t, ChatUserInfo> m_sessionChatIdMap;
        std::unordered_map<uint64_t, uint64_t> m_chatIdSessionMap;
        std::vector<std::set<uint64_t>> m_zoneMembers;

        void RemoveFromZone(uint64_t sessionID, uint16_t zoneID);
    };
}
