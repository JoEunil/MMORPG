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
import <array>;
import <vector>;
import Net.Initializer;
export import :State; // :State exports no declarations; SessionState stays hidden
import Net.ClientContext;
import Net.ClientContext.Pool;
import Net.IOCP.Overlapped;
import Net.Session.IPongReceiver;
import Net.Session.ISessionSocketCloser;
import Net.Config;
import Net.ClientContext.SendQueue;
import Core.Interface.ICachedClock;
import Core.LoggerGlobal;

export namespace Net{
    // 등록과 해제는 정방향·역방향 샤드를 함께 잠가 일관성을 유지한다.

    struct SessionEntry {
        SessionState state;
        ClientContext* context;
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

    struct SendQueueAccess {
    private:
        std::unique_lock<std::mutex> m_lock;
    public:
        SendQueue* queue = nullptr;
        SendQueueAccess(std::unique_lock<std::mutex> lock, SendQueue* target)
            : m_lock(std::move(lock)), queue(target) {}
    };

    class SessionManager : public IPongReceiver, public ISessionSocketCloser {
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> m_connectionCnt = 0;
        alignas(std::hardware_destructive_interference_size) std::atomic<uint64_t> m_sessionGenerator = 1;
        char padding[std::hardware_destructive_interference_size - sizeof(uint64_t)];
        std::array<SessionShard, SESSION_SHARD_SIZE> m_sessionShard;
        std::array<ReverseShard, SESSION_SHARD_SIZE> m_reverseShard;
        // AddSession과 Disconnect에 의해서만 추가, 제거가 처리됨.
        // 외부에서 절대 참조할 수 없도록 해야함

        void Initialize(ClientContextPool* c, Core::ICachedClock* cl) {
            for (int i = 0; i < SESSION_SHARD_SIZE; i++)
            {
                auto& shard = m_sessionShard[i];
                shard.sessions.reserve(MAX_CLIENT_CONNECTION / SESSION_SHARD_SIZE);
            }
            for (int i = 0; i < SESSION_SHARD_SIZE; i++)
            {
                auto& shard = m_reverseShard[i];
                shard.socketMap.reserve(MAX_CLIENT_CONNECTION / SESSION_SHARD_SIZE);
            }
            contextPool = c;
            clock = cl;
        }

        bool IsReady() const {
            if (contextPool == nullptr || clock == nullptr) {
                Core::sysLogger->LogError("SessionManager", "contextPool or clock not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        ClientContextPool* contextPool = nullptr;
        Core::ICachedClock* clock = nullptr;
        // ISessionSocketCloser를 통해서만 호출되도록 private으로 둔다.
        void CloseSockets() override;
        friend class Initializer;
    public:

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
            return it->second.state.BufferReceived(byte, clock->GetTimeMS());
        }

        ClientContext* GetContext(SOCKET  sock) const {
            auto& shard = m_sessionShard[(sock >> 2) & SESSION_SHARD_MASK];
            std::lock_guard lock(shard.mutex);
            auto it = shard.sessions.find(sock);
            return it != shard.sessions.end() ? it->second.context : nullptr;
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
        bool AddSession(SOCKET sock);
        bool Disconnect(SOCKET sock, uint64_t expectedSessionID);
        uint32_t GetConnectionCnt() const {
            return static_cast<uint32_t>(m_connectionCnt.load(std::memory_order_relaxed));
        }

        SendQueueAccess GetSendQueue(SOCKET sock, uint64_t expectedSessionID) const {
            auto& shard = m_sessionShard[(sock >> 2) & SESSION_SHARD_MASK];
            std::unique_lock lock(shard.mutex);
            auto it = shard.sessions.find(sock);
            SendQueue* queue = nullptr;
            if (it != shard.sessions.end() && it->second.state.GetSessionID() == expectedSessionID)
                queue = &it->second.context->GetSendQueue();
            return {std::move(lock), queue};
        }
    };
}
