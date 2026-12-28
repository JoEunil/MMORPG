module;


module Cache.Message.Queue;
import <memory>;
import <utility>;
import <thread>;
import <sstream>;
import <atomic>;
import <vector>;
import Base.Queue.BackPressurePolicy;
import Base.Queue.BlockingBackPressure;
import Cache.Config;
import Cache.Message.Dispatcher;
import Core.Cache.Message.Types;

namespace Cache {
    namespace {
        Base::Priority GetMessagePriority(uint16_t messageType) {
            switch (messageType)
            {
            case Core::MSG_CHARACTER_LIST_REQ:
            case Core::MSG_CHARACTER_STATE_REQ:
            case Core::MSG_INVENTORY_REQ:
            case Core::MSG_CURRENCY_REQ:
            case Core::MSG_DIAMOND_REQ:
            case Core::MSG_BAZAAR_MY_LIST:
            case Core::MSG_BAZAAR_SEARCH:
            case Core::MSG_DIAMOND_DEPOSIT:
            case Core::MSG_BAZAAR_REGISTER:
            case Core::MSG_BAZAAR_BUY:
            case Core::MSG_BAZAAR_CLAIM:
            case Core::MSG_BAZAAR_OUTBOX_LIST:
            case Core::MSG_BAZAAR_CHECK_OUTBOX:
            case Core::MSG_BAZAAR_CANCEL_LISTING:
            case Core::MSG_PROFILE_RENAME:
            case Core::MSG_INVENTORY_UPDATE:
                return Base::Priority::Droppable;
            // 정책: 버리면 다시 만들 수 없는 상태 저장만 넘칠 때 복구 로그로 보낸다.
            case Core::MSG_CURRENCY_DEPOSIT:
            case Core::MSG_CHARACTER_STATE_UPDATE:
                return Base::Priority::DurableOnOverflow;
            default:
                Core::errorLogger->LogWarn("InMemoryQueue", "unknown message priority", {{"func", __func__}, {"messageType", messageType}});
                return Base::Priority::Important;
            }
        }
    }

    bool InMemoryQueue::AppendRecoveryLog(const Core::IMessage* message) {
        return durableLogger != nullptr && durableLogger->Write(Core::DurableLogType::CacheMessage, message->GetBuffer(), message->GetLength());
    }

    Base::EnqueueResult InMemoryQueue::AppendIfDurable(const Core::IMessage* message, Base::Priority priority) {
        return priority == Base::Priority::DurableOnOverflow && AppendRecoveryLog(message) ? Base::EnqueueResult::AppendedToRecoveryLog : Base::EnqueueResult::Rejected;
    }

    void InMemoryQueue::ThreadFunc() {
        auto tid = std::this_thread::get_id();
        std::stringstream ss;
        ss << tid;
        Core::sysLogger->LogInfo("InMemoryQueue", "mq thread started", {{"func", __func__}, {"threadID", ss.str()}});
        Core::ScopedMessage work;
        while (m_workQueue.Dequeue(work))
        {
            messageDispatcher.Process(std::move(work));
        }
        Core::sysLogger->LogInfo("InMemoryQueue", "mq thread stopped", {{"func", __func__}, {"threadID", ss.str()}});
    }

    void InMemoryQueue::Start() {
        m_threads.resize(MQ_THREADPOOL_SIZE);
        m_running.store(true, std::memory_order_relaxed);
        for (int i = 0; i < MQ_THREADPOOL_SIZE; i++)
        {
            m_threads[i] = std::thread(&InMemoryQueue::ThreadFunc, this);
        }
    }


    void InMemoryQueue::Stop() {
        if (!m_running.exchange(false, std::memory_order_relaxed))
            return;

        m_workQueue.Stop();
        for (auto& t : m_threads) {
            if (t.joinable())
                t.join();
        }
    }

    std::pair<Base::EnqueueResult, const char*> InMemoryQueue::TryEnqueue(const Core::IMessage* msg, Base::Priority priority) {
        // 제약: 멈춘 큐에 넣은 메시지는 처리되지 않으므로, 멈춘 뒤에는 복구 로그로만 보낸다. 종료 순서상 Core가 먼저 멈춰 늦게 온 요청만 해당한다.
        if (!m_running.load(std::memory_order_relaxed))
            return {AppendIfDurable(msg, priority), "queue stopped"};
        auto cacheMsg = messagePool.AcquireScoped();
        if (!cacheMsg)
            return {AppendIfDurable(msg, priority), "message pool exhausted"};
        if (cacheMsg->GetCapacity() < msg->GetLength())
            return {AppendIfDurable(msg, priority), "message exceeds receiver capacity"};

        std::memcpy(cacheMsg->GetBuffer(), msg->GetBuffer(), msg->GetLength());
        cacheMsg->SetLength(msg->GetLength());
        return {m_workQueue.Enqueue(std::move(cacheMsg), priority), "queue full"};
    }

    void InMemoryQueue::LogRejected(const Core::IMessage* msg, Base::Priority priority, const char* reason) const {
        const auto* header = Core::parseMsgHeader(msg->GetBuffer());
        if (priority == Base::Priority::Droppable) {
            Core::errorLogger->LogWarn("InMemoryQueue", "message rejected", {{"func", __func__}, {"reason", reason},
                {"sessionID", header->sessionID}, {"messageType", header->messageType}});
            return;
        }
        // 메시지 내용은 남기지 않는다. 캐릭터 상태는 CacheCommandSender가 거절될 때 바이트를 남긴다.
        Core::errorLogger->LogError("InMemoryQueue", "message rejected", {{"func", __func__}, {"reason", reason},
            {"sessionID", header->sessionID}, {"messageType", header->messageType},
            {"recoveryLog", priority != Base::Priority::DurableOnOverflow ? "not used" : durableLogger ? "write failed" : "not configured"}});
    }

    Base::EnqueueResult InMemoryQueue::EnqueueMessage(const Core::IMessage* msg) {
        // 정책: 깨진 메시지는 복구해도 쓸 수 없으므로 복구 로그에 남기지 않는다.
        if (msg == nullptr || msg->GetLength() < sizeof(Core::MsgHeader) || msg->GetLength() > msg->GetCapacity()) {
            Core::errorLogger->LogWarn("InMemoryQueue", "invalid message", {{"func", __func__}});
            return Base::EnqueueResult::Rejected;
        }
        const Base::Priority priority = GetMessagePriority(Core::parseMsgHeader(msg->GetBuffer())->messageType);
        const auto [result, reason] = TryEnqueue(msg, priority);
        if (result == Base::EnqueueResult::Rejected)
            LogRejected(msg, priority, reason);
        return result;
    }
}
