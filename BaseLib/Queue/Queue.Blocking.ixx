module;
#include <cstdint>

export module Base.Queue.Blocking;
import <atomic>;
import <thread>;
import <type_traits>;
import <utility>;
import Base.Queue.MPMC;
import Base.DrainableSemaphore;

export namespace Base {
	// 정책: 생산자는 포화 시 바로 실패하고, 소비자는 작업 발행이나 종료 알림까지 대기한다.
	// 동기화: Drain 시 큐 삽입과 permit 발행은 Stop 전에 끝나야 한다.
	template <typename T, size_t Size, bool Drain>
	class BlockingQueue {
	public:
		BlockingQueue() : m_queue(), m_semaphore() {}
		bool push(const T& item) requires std::is_copy_constructible_v<T> {
			return push(T(item));
		}
		bool push(T&& item) {
			if (!m_queue.push(std::move(item))) {
				return false;
			}
			m_semaphore.Release();
			return true;
		}
		bool pop(T& item) {
			if (!m_semaphore.Acquire())
				return false;
			while (!m_queue.pop(item)) {
				std::this_thread::yield(); // 앞선 슬롯의 데이터가 아직 발행되지 않았을 수 있다.
			}
			return true;
		}
		void Stop() {
			m_semaphore.Close();
		}

	private:
		MPMCQueue<T, Size> m_queue;
		DrainableSemaphore<Drain> m_semaphore;
	};
}
