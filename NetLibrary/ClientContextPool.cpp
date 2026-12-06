#include "pch.h"
#include "ClientContextPool.h"

#include "ClientContext.h"
#include "Config.h"

#include <cassert>

namespace Net {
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
        m_contexts.resize(MAX_CLIENT_CONNECTION * 3);
        for (auto& ctx : m_contexts)
            ctx = new ClientContext;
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
