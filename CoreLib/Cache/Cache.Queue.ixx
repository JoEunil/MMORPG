module;

export module Core.Cache.Queue;
import <mutex>;
import <atomic>;
import <condition_variable>;
import <thread>;
import <vector>;
import Base.Queue.Ring;

import Core.Interface.IMessageQueue;
import Core.Cache.Message.Pool;
import Core.Cache.Config;
import Core.Cache.ResponseHandler;
import Base.Queue.BackPressurePolicy;
import Core.Interface.IMessage;

export namespace Core {
	// Cache 응답을 받아 CacheResponseHandler로 넘기는 큐
	class InMemoryQueue :public IMessageQueue{
	public:
		InMemoryQueue(CacheResponseHandler& handler, CoreMessagePool& messagePool)
			: handler(handler), messagePool(messagePool) {}

		void Start();
		void Stop();

		~InMemoryQueue() {
			Stop();
		}
		Base::EnqueueResult EnqueueMessage(const IMessage* msg) override;

	private:
		std::vector<std::thread> m_threads;
		Base::RingQueue<CoreMessagePool::ScopedMessage, MQ_SIZE> m_sharedQueue;
		std::mutex m_queueMutex;
		std::condition_variable m_workAvailable;

		std::atomic<bool> m_running = false;

		CacheResponseHandler& handler;
		CoreMessagePool& messagePool;

		void ThreadFunc();
	};
}
