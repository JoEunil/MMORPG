module;

#include <winsock2.h>
#include <cstdint>

export module Net.ClientContext.Pool;
import <atomic>;
import <bit>;
import <mutex>;
import <memory>;
import <new>;
import <vector>;
import Net.Initializer;
import Net.Config;
import Net.ClientContext;
import Base.Queue.Ring;
import Core.LoggerGlobal;

export namespace Net {
    class ClientContextPool {
        std::vector<std::unique_ptr<ClientContext>> m_ownedContexts;
        std::vector<ClientContext*> m_contexts; // LIFO
        Base::RingQueue<ClientContext*, std::bit_ceil(MAX_CLIENT_CONNECTION * 3u)> m_flushQ; // ring queue, FIFO

        mutable std::mutex m_mutex;
        bool m_running = false;

        void Initialize();
        bool IsReady() const {
            if (!m_running) {
                Core::errorLogger->LogError("ClientContextPool", "not running", {{"func", __func__}});
                return false;
            }
            return true;
        }
        void FlushPendingLocked();

        friend class Initializer;
public:
        ClientContextPool();
        ~ClientContextPool();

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
