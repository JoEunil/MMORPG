module;
#include <mutex>
#include <atomic>
#include <condition_variable>
#include <thread>
#include <vector>

export module Core.Cache.InMemoryQueue;
import Core.Initializer.Declaration;
export import Base.RingQueue;

export import Core.Interface.IMessageQueue;
export import Core.Cache.MessagePool;
export import Core.Cache.Message;
export import Core.LoggerGlobal;
export import Core.Cache.CacheConfig;
import Core.Cache.CacheResponseHandler;

export namespace Core {
	// 수신 큐
	class InMemoryQueue :public IMessageQueue{
		std::vector<std::thread> m_threads;
		Base::RingQueue<CoreMessagePool::ScopedMessage, MQ_SIZE> m_sharedQueue;
		std::mutex m_queueMutex;
		std::condition_variable m_workAvailable;

		std::atomic<bool> m_running = false;

		CacheResponseHandler* handler = nullptr;
        CoreMessagePool* messagePool = nullptr;
		void Initialize(CacheResponseHandler* h, CoreMessagePool* m) {
			handler = h;
            messagePool = m;
		}
        
        bool IsReady() {
            if (handler == nullptr) {
                sysLogger->LogError("InMemoryQueue", "handler not initialized", {{"func", __func__}});
                return false;
            }
            if (messagePool == nullptr) {
                sysLogger->LogError("InMemoryQueue", "messagePool not initialized", {{"func", __func__}});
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
		Base::EnqueueResult EnqueueMessage(const IMessage* msg) override;
	};
}
