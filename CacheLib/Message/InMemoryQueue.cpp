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
        Base::Priority GetMessagePriority(const Core::IMessage* message) {
            if (message == nullptr || message->GetLength() < sizeof(Core::MsgHeader))
                return Base::Priority::Droppable;

            switch (Core::parseMsgHeader(message->GetBuffer())->messageType)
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
            case Core::MSG_BAZAAR_CANCEL:
            case Core::MSG_BAZAAR_BUY:
            case Core::MSG_BAZAAR_CLAIM:
            case Core::MSG_BAZAAR_CHECK_OUTBOX:
            case Core::MSG_BAZAAR_CANCEL_LISTING:
            case Core::MSG_PROFILE_RENAME:
            case Core::MSG_INVENTORY_UPDATE:
                return Base::Priority::Droppable;
            // 버려지면 사라지는 상태 저장. 상태를 저장하는 메시지 타입을 추가하면 여기에 넣는다.
            case Core::MSG_CURRENCY_DEPOSIT:
            case Core::MSG_CHARACTER_STATE_UPDATE:
                return Base::Priority::DurableOnOverflow;
            default:
                Core::errorLogger->LogWarn("InMemoryQueue", "unknown message priority", {{"func", __func__}, {"messageType", Core::parseMsgHeader(message->GetBuffer())->messageType}});
                return Base::Priority::Important;
            }
        }
    }

    bool InMemoryQueue::AppendRecoveryLog(const Core::IMessage* message) {
        if (message == nullptr || message->GetLength() < sizeof(Core::MsgHeader)) {
            Core::errorLogger->LogError("InMemoryQueue", "durable write failed - invalid message", {{"func", __func__}});
            return false;
        }

        const auto header = Core::parseMsgHeader(message->GetBuffer());
        if (durableLogger != nullptr && durableLogger->Write(Core::DurableLogType::CacheMessage, message->GetBuffer(), message->GetLength())) return true;

        // 캐릭터 상태 바이트는 CacheCommandSender가 남기므로 여기서는 실패만 기록한다.
        Core::errorLogger->LogError("InMemoryQueue", "durable write failed", {{"func", __func__}, {"sessionID", header->sessionID}, {"messageType", header->messageType}});
        return false;
    }

    Base::EnqueueResult InMemoryQueue::AppendIfDurable(const Core::IMessage* message, Base::Priority priority) {
        return priority == Base::Priority::DurableOnOverflow && AppendRecoveryLog(message)
            ? Base::EnqueueResult::AppendedToRecoveryLog : Base::EnqueueResult::Rejected;
    }

    void InMemoryQueue::ThreadFunc() {
        auto tid = std::this_thread::get_id();
        std::stringstream ss;
        ss << tid;
        Core::sysLogger->LogInfo("InMemoryQueue", "mq thread started", {{"func", __func__}, {"threadID", ss.str()}});
        Core::ScopedMessage work;
        while (m_workQueue.Dequeue(work))
        {
            messageDispatcher->Process(std::move(work));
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

    Base::EnqueueResult InMemoryQueue::EnqueueMessage(const Core::IMessage* msg) {
        // 깨진 메시지는 복구해도 쓸 수 없으므로 복구 로그에 남기지 않는다.
        if (msg == nullptr || msg->GetLength() < sizeof(Core::MsgHeader) || msg->GetLength() > msg->GetCapacity()) {
            Core::errorLogger->LogWarn("InMemoryQueue", "invalid message", {{"func", __func__}});
            return Base::EnqueueResult::Rejected;
        }
        const Base::Priority priority = GetMessagePriority(msg);
        // 종료 순서상 core가 먼저 멈추므로 늦게 온 요청만 여기에 온다.
        if (!m_running.load(std::memory_order_relaxed))
            return AppendIfDurable(msg, priority);
        auto cacheMsg = messagePool->AcquireScoped();
        if (!cacheMsg) {
            const auto result = AppendIfDurable(msg, priority);
            if (result == Base::EnqueueResult::Rejected)
                Core::errorLogger->LogError("InMemoryQueue", "message pool exhausted", {{"func", __func__}});
            return result;
        }
        if (cacheMsg->GetCapacity() < msg->GetLength()) {
            const auto result = AppendIfDurable(msg, priority);
            if (result == Base::EnqueueResult::Rejected)
                Core::errorLogger->LogError("InMemoryQueue", "message exceeds receiver capacity", {{"func", __func__}});
            return result;
        }
        std::memcpy(cacheMsg->GetBuffer(), msg->GetBuffer(), msg->GetLength());
        cacheMsg->SetLength(msg->GetLength());

        if (!m_running.load(std::memory_order_relaxed))
            return AppendIfDurable(msg, priority);
        const auto result = m_workQueue.Enqueue(cacheMsg, priority);
        if (result == Base::EnqueueResult::Rejected) {
            const auto messageType = Core::parseMsgHeader(cacheMsg->GetBuffer())->messageType;
            if (priority != Base::Priority::Droppable)
                Core::errorLogger->LogError("InMemoryQueue", "queue rejected important message", {{"func", __func__}, {"messageType", messageType}});
            else
                Core::errorLogger->LogWarn("InMemoryQueue", "queue rejected message", {{"func", __func__}, {"messageType", messageType}});
            return Base::EnqueueResult::Rejected;
        }

        return result;
    }
}
