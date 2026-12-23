module;
#include <cstddef>

export module Base.Queue.BlockingBackPressure;
import <bit>;
import <functional>;
import <thread>;
import <type_traits>;
import <utility>;
import Base.Queue.BackPressurePolicy;
import Base.Queue.MPMC;
import Base.DrainableSemaphore;

export namespace Base
{
	// 정책: 기본 큐 포화 시 중요도에 따라 defer 큐나 복구 로그를 사용한다.
	//       소비자는 두 큐에서 defer 큐를 먼저 확인한다.
	// 동기화: 두 큐가 permit을 공유한다. Drain 시 permit 발행은 Stop 전에 끝나야 한다.
	template <typename T, size_t Size, size_t DeferSize, bool Drain>
	class BlockingBackPressureQueue {
	public:
		void SetDurableLog(std::function<EnqueueResult(const T&)> durableLog) { m_durableLog = std::move(durableLog); }

		void Stop() {
			m_semaphore.Close();
		}

		EnqueueResult Enqueue(const T& item, Priority priority) requires std::is_copy_constructible_v<T> {
			return Enqueue(T(item), priority);
		}

		// 정책: 큐에 넣지 못하면 item을 이동하지 않는다.
		EnqueueResult Enqueue(T&& item, Priority priority) {
			if (m_queue.push(std::move(item))) {
				m_semaphore.Release();
				return EnqueueResult::Queued;
			}

			if (priority == Priority::Droppable) {
				return EnqueueResult::Rejected;
			}
			if (!m_deferQueue.push(std::move(item))) {
				return priority == Priority::DurableOnOverflow && m_durableLog
					? m_durableLog(item) : EnqueueResult::Rejected;
			}
			m_semaphore.Release();
			return EnqueueResult::Queued;
		}

		bool Dequeue(T& out) {
			if (!m_semaphore.Acquire())
				return false;
			while (true)
			{
				if (m_deferQueue.pop(out)) {
					break;
				}

				if (m_queue.pop(out)) {
					break;
				}
				std::this_thread::yield(); // permit을 얻은 뒤에도 큐의 첫 슬롯이 아직 발행되지 않았을 수 있다.
			}
			return true;
		}

	private:
		MPMCQueue<T, Size> m_queue;
		MPMCQueue<T, DeferSize> m_deferQueue;
		DrainableSemaphore<Drain> m_semaphore;
		std::function<EnqueueResult(const T&)> m_durableLog;
	};
}
