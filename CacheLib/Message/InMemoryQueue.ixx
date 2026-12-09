module;

#include <atomic>
#include <thread>
#include <vector>

export module Cache.InMemoryQueue;
import Cache.Initializer.Declaration;
import Base.BlockingBackPressureQueue;
import Base.BackPressurePolicy;
import Cache.Config;
import Cache.MessageDispatcher;
export import Core.Interface.IMessageQueue;
export import Core.Interface.IMessage;
export import Core.Cache.MessageTypes;
export import Core.LoggerGlobal;
export import Core.Interface.IDurableLog;
export import Core.Interface.IMessagePool;

export namespace Cache {
    class InMemoryQueue :public Core::IMessageQueue {
        std::vector<std::thread> m_threads;
        Base::BlockingBackPressureQueue<Core::ScopedMessage, MQ_SIZE, MQ_DEFER_SIZE, true> m_workQueue;

        std::atomic<bool> m_running = false;
        MessageDispatcher* messageDispatcher = nullptr;
        Core::IMessagePool* messagePool = nullptr;
        Core::IDurableLog* durableLogger = nullptr;

        bool WriteDurable(const Core::IMessage* message);

        void Initialize(MessageDispatcher* h, Core::IMessagePool* m, Core::IDurableLog* d) {
            messageDispatcher = h;
            messagePool = m;
            durableLogger = d;
            m_workQueue.SetDurableLog([this](const Core::ScopedMessage& message) {
                return WriteDurable(message.get());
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
