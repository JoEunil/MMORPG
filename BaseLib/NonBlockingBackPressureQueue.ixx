module;
#include <cstddef>

export module Base.Queue.NonBlockingBackPressure;
import <atomic>;
import <bit>;
import <functional>;
import <utility>;
import Base.Queue.BackPressurePolicy;
import Base.Queue.MPMC;

export namespace Base {
	template <typename T, size_t Size, size_t DeferSize>
	class NonBlockingBackPressureQueue {
		MPMCQueue<T, Size> m_queue;
		MPMCQueue<T, DeferSize> m_deferQueue;
		std::function<EnqueueResult(const T&)> m_durableLog;
		std::atomic<bool> m_degraded{ false };

	public:
		// 두 큐가 모두 거절한 DurableOnOverflow 작업에만 호출된다.
		void SetDurableLog(std::function<EnqueueResult(const T&)> durableLog) { m_durableLog = std::move(durableLog); }

		// Use primary capacity first; preserve this work in defer under congestion.
		EnqueueResult EnqueueDeferred(T& item) { return Enqueue(item, Priority::Important); }
		EnqueueResult EnqueueDeferred(T&& item) { return Enqueue(item, Priority::Important); }

		EnqueueResult Enqueue(T&& item, Priority priority = Priority::Droppable) {
			return Enqueue(item, priority);
		}

		EnqueueResult Enqueue(T& item, Priority priority = Priority::Droppable) {
			if (!m_degraded.load(std::memory_order_relaxed)) {
				if (m_queue.push(item)) {
					return EnqueueResult::Queued;
				}
				m_degraded.store(true, std::memory_order_relaxed);
			}

			if (priority == Priority::Droppable) {
				return EnqueueResult::Rejected;
			}
			if (!m_deferQueue.push(item)) {
				return priority == Priority::DurableOnOverflow && m_durableLog
					? m_durableLog(item) : EnqueueResult::Rejected;
			}
			return EnqueueResult::Queued;
		}

		// 전체 FIFO는 보장하지 않는다.
		bool Dequeue(T& out) {
			if (m_degraded.load(std::memory_order_relaxed)) {
				if (m_queue.pop(out)) {
					return true;
				}
				if (m_deferQueue.pop(out)) {
					return true;
				}

				m_degraded.store(false, std::memory_order_relaxed);
				return false;
			}

			// 복구 전환과 concurrent producer의 defer push는 직렬화되지 않는다.
			// 전환 직후 늦게 publish된 defer 작업을 먼저 회수한다.
			if (m_deferQueue.pop(out)) {
				return true;
			}

			return m_queue.pop(out);
		}
	};
}
