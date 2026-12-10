module;


export module Cache.Message.Queue;
import <atomic>;
import <thread>;
import <vector>;
import Cache.Initializer;
import Base.Queue.BlockingBackPressure;
import Base.Queue.BackPressurePolicy;
import Cache.Config;
import Cache.Message.Dispatcher;
import Core.Interface.IMessageQueue;
import Core.Interface.IMessage;
import Core.Cache.Message.Types;
import Core.LoggerGlobal;
import Core.Interface.IDurableLog;
import Core.Interface.IMessagePool;

export namespace Cache {
    class InMemoryQueue :public Core::IMessageQueue {
        std::vector<std::thread> m_threads;
        Base::BlockingBackPressureQueue<Core::ScopedMessage, MQ_SIZE, MQ_DEFER_SIZE, true> m_workQueue;

        std::atomic<bool> m_running = false;
        MessageDispatcher* messageDispatcher = nullptr;
        Core::IMessagePool* messagePool = nullptr;
        Core::IDurableLog* durableLogger = nullptr;

        bool AppendRecoveryLog(const Core::IMessage* message);
        Base::EnqueueResult AppendIfDurable(const Core::IMessage* message, Base::Priority priority);

        void Initialize(MessageDispatcher* h, Core::IMessagePool* m, Core::IDurableLog* d) {
            messageDispatcher = h;
            messagePool = m;
            durableLogger = d;
            m_workQueue.SetDurableLog([this](const Core::ScopedMessage& message) {
                return AppendRecoveryLog(message.get())
                    ? Base::EnqueueResult::AppendedToRecoveryLog : Base::EnqueueResult::Rejected;
            });
        }

        bool IsReady() {
            if (messageDispatcher == nullptr) {
                Core::sysLogger->LogError("InMemoryQueue", "message dispatcher not initialized", {{"func", __func__}});
                return false;
            }
            if (messagePool == nullptr) {
                Core::sysLogger->LogError("InMemoryQueue", "messagePool not initialized", {{"func", __func__}});
                return false;
            }
            if (durableLogger == nullptr) {
                Core::sysLogger->LogError("InMemoryQueue", "durable logger not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }

        void Start();
        void Stop();

        void ThreadFunc();
        friend class Initializer;

    public:
        ~InMemoryQueue() {
            Stop();
        }
        Base::EnqueueResult EnqueueMessage(const Core::IMessage* msg) override;
    };
}
