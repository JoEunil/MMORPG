module;

#include <winsock2.h>
#include <cstdint>
#include <cassert>

export module Net.Session;
import <mutex>;
import <atomic>;
import <new>;
import <unordered_map>;
import <functional>;
import <utility>;
import <optional>;
import <array>;
import <vector>;
export import :State; // :State exports no declarations; SessionState stays hidden
import Net.ClientContext;
import Net.ClientContext.Pool;
import Net.Session.IPongReceiver;
import Net.Config;
import Net.ClientContext.SendQueue;
import Net.Session.Socket;
import Net.Session.SocketPool;
import Core.Interface.ICachedClock;
import Core.LoggerGlobal;

export namespace Net{
    struct SessionEntry {
        SessionState state;
        ClientContext* context;
        SessionSocket* socket;
    };

    struct SessionRef {
        ClientContext& context;
        SessionSocket& socket;
    };

    struct alignas(std::hardware_destructive_interference_size) SessionShard {
        mutable std::mutex mutex;
        std::unordered_map<SOCKET, SessionEntry> sessions;
    };
    struct alignas(std::hardware_destructive_interference_size) ReverseShard {
        mutable std::mutex mutex;
        std::unordered_map<uint64_t, SOCKET> socketMap; // session -> socket 조회용도
    };
    struct PingStruct {
        SOCKET socket;
        uint64_t session;
        uint64_t rtt;
        bool isAlive;
    };

    // 정책: 세션 ID는 1부터 증가시키며 재사용하지 않는다. 소켓 핸들은 OS가 재사용하므로, 소켓으로 찾은 항목은 세션 ID까지 비교한다.
    // 동기화: 소켓 기준 shard와 세션 ID 기준 reverse shard로 나눠 잠근다. 등록과 해제는 두 shard를 함께 잠근다.
    // 동기화: 잠금 순서는 shard 락 → SessionSocketPool 락 → ClientContextPool 락 → ClientContext 락이다.
    // 동기화: shard 락은 맵 조회와 등록·해제에만 쓴다. 송신 큐는 SendQueue, I/O 제출과 소켓 닫기는 SessionSocket의 세션별 락이 맡으므로 다른 세션끼리는 경합하지 않는다.
    class SessionManager : public IPongReceiver {
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> m_connectionCnt = 0;
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> m_sessionGenerator = 1;
        char padding[std::hardware_destructive_interference_size - sizeof(uint64_t)];
        std::array<SessionShard, SESSION_SHARD_SIZE> m_sessionShard;
        std::array<ReverseShard, SESSION_SHARD_SIZE> m_reverseShard;
        // AddSession과 Disconnect에 의해서만 추가, 제거가 처리됨.
        // 외부에서 절대 참조할 수 없도록 해야함

        ClientContextPool& contextPool;
        SessionSocketPool& socketPool;
        Core::ICachedClock& clock;
    public:
        SessionManager(ClientContextPool& c, SessionSocketPool& sp, Core::ICachedClock& cl) : contextPool(c), socketPool(sp), clock(cl) {
            for (auto& shard : m_sessionShard)
                shard.sessions.reserve(MAX_CLIENT_CONNECTION / SESSION_SHARD_SIZE);
            for (auto& shard : m_reverseShard)
                shard.socketMap.reserve(MAX_CLIENT_CONNECTION / SESSION_SHARD_SIZE);
        }

        // session
        uint64_t GetSession(SOCKET sock) const {
            auto& shard = m_sessionShard[(sock >> 2) & SESSION_SHARD_MASK];
            std::lock_guard lock(shard.mutex);
            auto it = shard.sessions.find(sock);
            if (it == shard.sessions.end())
                return 0;
            return it->second.state.GetSessionID();
        }

        // Ping loop에서만 호출: 생존 상태를 복사하고 해당 tick의 미응답 수를 증가한다.
        void PreparePing(int shardID, std::vector<PingStruct>& out);

        void SetContextInvalid(SOCKET sock, uint64_t expectedSessionID) {
            auto& shard = m_sessionShard[(sock >> 2) & SESSION_SHARD_MASK];
            std::lock_guard lock(shard.mutex);
            auto it = shard.sessions.find(sock);
            if (it != shard.sessions.end() && it->second.state.GetSessionID() == expectedSessionID)
                it->second.state.SetContextInvalid();
        }
        bool UpdateFlood(SOCKET sock, uint64_t expectedSessionID, uint16_t byte) {
            auto& shard = m_sessionShard[(sock >> 2) & SESSION_SHARD_MASK];
            std::lock_guard lock(shard.mutex);
            auto it = shard.sessions.find(sock);
            if (it == shard.sessions.end() || it->second.state.GetSessionID() != expectedSessionID)
                return false;
            // Ping 임계치 판정은 다음 Ping loop가 담당한다. 이번 PONG이
            // 카운트를 초기화할 기회를 수신 경로에서 먼저 차단하지 않는다.
            return it->second.state.BufferReceived(byte, clock.GetTimeMS());
        }

        std::optional<SessionRef> FindSession(SOCKET sock, uint64_t expectedSessionID) const {
            auto& shard = m_sessionShard[(sock >> 2) & SESSION_SHARD_MASK];
            std::lock_guard lock(shard.mutex);
            auto it = shard.sessions.find(sock);
            if (it == shard.sessions.end() || it->second.state.GetSessionID() != expectedSessionID)
                return std::nullopt;
            return SessionRef{ *it->second.context, *it->second.socket };
        }

        // reverse
        SOCKET GetSocket(uint64_t s) const {
            auto& shard = m_reverseShard[s & SESSION_SHARD_MASK];
            std::lock_guard lock(shard.mutex);
            auto it = shard.socketMap.find(s);
            return it != shard.socketMap.end() ? it->second : INVALID_SOCKET;
        }

        //session, reverse
        void PongReceived(uint64_t session, uint64_t rtt) override {
            SOCKET sock = GetSocket(session);
            if (sock == INVALID_SOCKET)
                return;
            auto& shard = m_sessionShard[(sock >> 2) & SESSION_SHARD_MASK];
            std::lock_guard lock(shard.mutex);
            auto it = shard.sessions.find(sock);
            if (it == shard.sessions.end() || it->second.state.GetSessionID() != session)
                return;
            it->second.state.PongReceived(rtt);
        }
        std::optional<uint64_t> AddSession(SOCKET sock);
        bool Disconnect(SOCKET sock, uint64_t expectedSessionID);
        uint32_t GetConnectionCnt() const {
            return static_cast<uint32_t>(m_connectionCnt.load(std::memory_order_relaxed));
        }

        SendQueue::Access GetSendQueue(SOCKET sock, uint64_t expectedSessionID) const {
            const std::optional<SessionRef> session = FindSession(sock, expectedSessionID);
            if (!session)
                return {};
            return session->context.LockSendQueue(expectedSessionID);
        }
    };
}
