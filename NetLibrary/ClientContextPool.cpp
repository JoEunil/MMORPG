module;

#include <cassert>
#include <memory>
#include <mutex>
#include <vector>

module Net.ClientContextPool;
import Net.ClientContext;
import Net.Config;

namespace Net {
    ClientContextPool::ClientContextPool() = default;
    ClientContextPool::~ClientContextPool() = default;

    void ClientContextPool::FlushPendingLocked() {
        ClientContext* context = nullptr;
        while (m_flushQ.pop(context))
        {
            if (!context->CanRecycle()) {
                const bool requeued = m_flushQ.push(context);
                assert(requeued);
                break;
            }
            m_contexts.push_back(context);
        }
    }

    void ClientContextPool::Initialize()
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        std::vector<std::unique_ptr<ClientContext>> ownedContexts;
        std::vector<ClientContext*> contexts;
        ownedContexts.reserve(MAX_CLIENT_CONNECTION * 3);
        contexts.reserve(MAX_CLIENT_CONNECTION * 3);
        for (int i = 0; i < MAX_CLIENT_CONNECTION * 3; ++i) {
            ownedContexts.push_back(std::make_unique<ClientContext>());
            contexts.push_back(ownedContexts.back().get());
        }
        m_ownedContexts.swap(ownedContexts);
        m_contexts.swap(contexts);
        m_running = true;
    }

    ClientContext* ClientContextPool::Acquire(uint64_t session)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_contexts.empty())
            return nullptr;
        ClientContext* ctx = m_contexts.back();
        m_contexts.pop_back();
        ctx->InitSession(session);

        if (m_flushQ.size() > FLUSH_CONTEXTPOOL)
            FlushPendingLocked();
        return ctx;
    }

    void ClientContextPool::Return(ClientContext* context)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        context->Disconnect();
        const bool queued = m_flushQ.push(context);
        assert(queued);
    }
}
