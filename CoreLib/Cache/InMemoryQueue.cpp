module;
#include <cstring>

module Core.Cache.Queue;
import <condition_variable>;
import <mutex>;
import <thread>;
import <atomic>;
import <sstream>;

import Core.LoggerGlobal;
import Core.Cache.ResponseHandler;
import Base.Queue.BackPressurePolicy;
import Core.Cache.Message.Types;
import Core.Interface.IMessage;

namespace Core {
    void InMemoryQueue::ThreadFunc() {
        auto tid = std::this_thread::get_id();
        std::stringstream ss;
        ss << tid;
        sysLogger->LogInfo("InMemoryQueue", "mq thread started", {{"func", __func__}, {"threadID", ss.str()}});
        while (true)
        {
            CoreMessagePool::ScopedMessage work;
            {
                std::unique_lock<std::mutex> lock(m_queueMutex);
                m_workAvailable.wait(lock, [this] {
                    return !m_running.load(std::memory_order_relaxed) || !m_sharedQueue.empty();
                });

                if (!m_running.load(std::memory_order_relaxed))
                    break;

                if (!m_sharedQueue.pop(work))
                    continue;
            }

            handler.Process(work.get());
        }
        sysLogger->LogInfo("InMemoryQueue", "mq thread stopped", {{"func", __func__}, {"threadID", ss.str()}});
    }

    void InMemoryQueue::Start() {
        m_running.store(true, std::memory_order_relaxed);
		m_threads.resize(MQ_THREADPOOL_SIZE);
        for (int i = 0; i < MQ_THREADPOOL_SIZE; i++)
        {
            m_threads[i] = std::thread(&InMemoryQueue::ThreadFunc, this);
        }
    }

    void InMemoryQueue::Stop() {
        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            if (!m_running.exchange(false, std::memory_order_relaxed))
                return;
        }

        m_workAvailable.notify_all();
        for (auto& t : m_threads) {
            if (t.joinable())
                t.join();
        }

        // 종료 중이라 남은 캐시 응답은 클라이언트에 보내지 않는다.
        CoreMessagePool::ScopedMessage dropped;
        std::lock_guard<std::mutex> lock(m_queueMutex);
        while (m_sharedQueue.pop(dropped)) {
            dropped.reset();
        }
    }

    Base::EnqueueResult InMemoryQueue::EnqueueMessage(const Core::IMessage* msg) {
        if (!m_running.load(std::memory_order_relaxed))
            return Base::EnqueueResult::Rejected;
        if (msg == nullptr || msg->GetLength() < sizeof(MsgHeader) || msg->GetLength() > msg->GetCapacity())
            return Base::EnqueueResult::Rejected;
        auto coreMsg = messagePool.AcquireScoped();
        if (coreMsg == nullptr) {
            errorLogger->LogWarn("InMemoryQueue", "message pool empty", {{"func", __func__}});
            return Base::EnqueueResult::Rejected;
        }
        if (coreMsg->GetCapacity() < msg->GetLength())
            return Base::EnqueueResult::Rejected;
        std::memcpy(coreMsg->GetBuffer(), msg->GetBuffer(), msg->GetLength());
        coreMsg->SetLength(msg->GetLength());

        bool enqueued = false;
        bool queueFull = false;
        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            if (m_running.load(std::memory_order_relaxed)) {
                if (m_sharedQueue.push(std::move(coreMsg))) {
                    enqueued = true;
                }
                else {
                    queueFull = true;
                }
            }
        }

        if (!enqueued) {
            if (queueFull)
                errorLogger->LogWarn("InMemoryQueue", "queue full", {{"func", __func__}});
            return Base::EnqueueResult::Rejected;
        }

        m_workAvailable.notify_one();
        return Base::EnqueueResult::Queued;
    }
}
