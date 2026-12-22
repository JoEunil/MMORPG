module;

#include <cstdint>

export module Cache.Message.Queue;
import <atomic>;
import <thread>;
import <utility>;
import <vector>;
import Base.Queue.BlockingBackPressure;
import Base.Queue.BackPressurePolicy;
import Cache.Config;
import Cache.Message.Dispatcher;
import Core.Interface.IMessageQueue;
import Core.Interface.IMessage;
import Core.LoggerGlobal;
import Core.Interface.IDurableLog;
import Core.Interface.IMessagePool;

export namespace Cache {
    class InMemoryQueue :public Core::IMessageQueue {
    public:
        InMemoryQueue(MessageDispatcher& dispatcher, Core::IMessagePool& pool, Core::IDurableLog* durableLog)
            : messageDispatcher(dispatcher), messagePool(pool), durableLogger(durableLog) {
            m_workQueue.SetDurableLog([this](const Core::ScopedMessage& message) {
                return AppendRecoveryLog(message.get())
                    ? Base::EnqueueResult::AppendedToRecoveryLog : Base::EnqueueResult::Rejected;
            });
        }
        ~InMemoryQueue() {
            Stop();
        }
        void Start();
        void Stop();
        Base::EnqueueResult EnqueueMessage(const Core::IMessage* msg) override;

    private:
        std::vector<std::thread> m_threads;
        Base::BlockingBackPressureQueue<Core::ScopedMessage, MQ_SIZE, MQ_DEFER_SIZE, true> m_workQueue;
        std::atomic<bool> m_running = false;
        MessageDispatcher& messageDispatcher;
        Core::IMessagePool& messagePool;
        // 정책: 복구 로그는 선택이다. null이면 큐가 넘칠 때 durable 요청도 버린다.
        Core::IDurableLog* const durableLogger;

        bool AppendRecoveryLog(const Core::IMessage* message);
        Base::EnqueueResult AppendIfDurable(const Core::IMessage* message, Base::Priority priority);
        std::pair<Base::EnqueueResult, const char*> TryEnqueue(const Core::IMessage* message, Base::Priority priority);
        void LogRejected(const Core::IMessage* message, Base::Priority priority, const char* reason) const;
        void ThreadFunc();
    };
}
