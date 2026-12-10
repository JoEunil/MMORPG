module;

export module Core.Cache.InMemoryQueue;
import <mutex>;
import <atomic>;
import <condition_variable>;
import <thread>;
import <vector>;
import Core.Initializer;
import Base.Queue.Ring;

import Core.Interface.IMessageQueue;
import Core.Cache.MessagePool;
import Core.Cache.Message;
import Core.LoggerGlobal;
import Core.Cache.CacheConfig;
import Core.Cache.CacheResponseHandler;
import Base.Queue.BackPressurePolicy;
import Core.Interface.IMessage;
import Core.Interface.IMessagePool;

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
