module;
#include <cstddef>

export module Base.Queue.NonBlockingBackPressure;
import <atomic>;
import <bit>;
import <functional>;
import <type_traits>;
import <utility>;
import Base.Queue.BackPressurePolicy;
import Base.Queue.MPMC;

export namespace Base {
	// 정책: 기본 큐가 포화되면 degraded 상태로 전환해 중요 작업을 defer 큐에 넣는다.
	//       degraded 상태에서는 기본 큐부터 소비하고, 두 큐에서 꺼낼 작업을 찾지 못하면 정상 상태로 돌아간다.
	// 동기화: m_degraded는 relaxed로 읽고 쓴다. 전환이 늦게 보여도 일시적 drop·defer만 발생할 뿐 정합성은 깨지지 않으며,
	//         두 큐가 모두 빌 때까지 유지해 빈번한 상태 진동을 막는다.
	template <typename T, size_t Size, size_t DeferSize>
	class NonBlockingBackPressureQueue {
	public:
		void SetDurableLog(std::function<EnqueueResult(const T&)> durableLog) { m_durableLog = std::move(durableLog); }

		EnqueueResult EnqueueDeferred(const T& item) requires std::is_copy_constructible_v<T> { return Enqueue(item, Priority::Important); }
		EnqueueResult EnqueueDeferred(T&& item) { return Enqueue(std::move(item), Priority::Important); }

		EnqueueResult Enqueue(const T& item, Priority priority = Priority::Droppable) requires std::is_copy_constructible_v<T> {
			return Enqueue(T(item), priority);
		}

		// 정책: 큐에 넣지 못하면 item을 이동하지 않는다.
		EnqueueResult Enqueue(T&& item, Priority priority = Priority::Droppable) {
			if (!m_degraded.load(std::memory_order_relaxed)) {
				if (m_queue.push(std::move(item))) {
					return EnqueueResult::Queued;
				}
				m_degraded.store(true, std::memory_order_relaxed);
			}

			if (priority == Priority::Droppable) {
				return EnqueueResult::Rejected;
			}
			if (!m_deferQueue.push(std::move(item))) {
				return priority == Priority::DurableOnOverflow && m_durableLog
					? m_durableLog(item) : EnqueueResult::Rejected;
			}
			return EnqueueResult::Queued;
		}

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

			// 제약: 정상 전환과 defer 발행이 겹칠 수 있어 정상 상태에서도 defer 큐를 먼저 확인한다.
			if (m_deferQueue.pop(out)) {
				return true;
			}

			return m_queue.pop(out);
		}

	private:
		MPMCQueue<T, Size> m_queue;
		MPMCQueue<T, DeferSize> m_deferQueue;
		std::function<EnqueueResult(const T&)> m_durableLog;
		std::atomic<bool> m_degraded{ false };
	};
}
