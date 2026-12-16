module;

#include <cstdint>

export module Net.ClientContext.Pool;
import <bit>;
import <mutex>;
import <memory>;
import <vector>;
import Net.Config;
import Net.ClientContext;
import Net.PacketFilter;
import Net.IOCP.Overlapped.Pool;
import Net.Session.IPongReceiver;
import Base.Queue.Ring;

export namespace Net {
    // 정책: 반환된 컨텍스트는 바로 재사용하지 않고 대기열에 둔다. 대기열이 FLUSH_CONTEXTPOOL을 넘으면 재활용 가능한(CanRecycle) 것만 옮긴다.
    // 동기화: 풀 락은 SessionManager shard 락 안쪽, ClientContext 락 바깥쪽에서 잡는다. 정리할 때는 컨텍스트 락을 기다리지 않는다.
    class ClientContextPool {
        PacketViewPool m_packetViewPool; // 제약: 컨텍스트들이 PacketView를 반납하므로 컨텍스트보다 먼저 선언해 나중에 소멸시킨다.
        std::vector<std::unique_ptr<ClientContext>> m_ownedContexts;
        std::vector<ClientContext*> m_contexts; // LIFO
        Base::RingQueue<ClientContext*, std::bit_ceil(MAX_CLIENT_CONNECTION * 3u)> m_flushQ; // ring queue, FIFO

        mutable std::mutex m_mutex;
        void FlushPendingLocked();

public:
        ClientContextPool(const NetPacketFilter& filter, OverlappedExPool& overlapped, IPongReceiver& pong) {
            std::lock_guard<std::mutex> lock(m_mutex);
            std::vector<std::unique_ptr<ClientContext>> ownedContexts;
            std::vector<ClientContext*> contexts;
            ownedContexts.reserve(MAX_CLIENT_CONNECTION * 3);
            contexts.reserve(MAX_CLIENT_CONNECTION * 3);
            for (int i = 0; i < MAX_CLIENT_CONNECTION * 3; ++i) {
                ownedContexts.push_back(std::make_unique<ClientContext>(filter, m_packetViewPool, overlapped, pong));
                contexts.push_back(ownedContexts.back().get());
            }
            m_ownedContexts.swap(ownedContexts);
            m_contexts.swap(contexts);
        }

        uint32_t GetFlushQueueSize() const {
            std::lock_guard<std::mutex> lock(m_mutex);
            return static_cast<uint32_t>(m_flushQ.size());
        }
        uint32_t GetContextPoolSize() const  {
            std::lock_guard<std::mutex> lock(m_mutex);
            return static_cast<uint32_t>(m_contexts.size());
        }
        ClientContext* Acquire(uint64_t session);
        void Return(ClientContext* context);
    };
}
