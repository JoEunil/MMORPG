module;
#include <cstdint>

export module Base.DrainableSemaphore;
import <atomic>;
import <new>;

export namespace Base {
	constexpr uint64_t CLOSING_FLAG = 1ULL << 63;
	constexpr uint64_t COUNT_MASK = (1ULL << 63) - 1;

	// 정책: Close 이후 새 permit 발행을 막는다. Drain은 남은 permit을 소진하고, HardStop은 획득을 중단한다.
	// 동기화: 종료 상태와 permit 수를 하나의 원자 값에서 갱신한다.
	template <bool Drain>
	class alignas(std::hardware_destructive_interference_size) DrainableSemaphore
	{
	public:
		void Close() {
			while (true)
			{
				uint64_t oldValue = m_semaphore.load(std::memory_order_relaxed);
				if ((oldValue & CLOSING_FLAG) > 0) {
					return;
				}
				if (m_semaphore.compare_exchange_weak(oldValue, oldValue | CLOSING_FLAG, std::memory_order_release, std::memory_order_relaxed)) {
					m_semaphore.notify_all();
					return;
				}
			}

		}

		void Release(uint64_t count) {
			while (true)
			{
				uint64_t oldValue = m_semaphore.load(std::memory_order_acquire);

				if (count > COUNT_MASK - (oldValue & COUNT_MASK)) // permit 수가 최상위 CLOSING_FLAG 비트를 침범하지 않도록 방어한다.
					return;

				if (CLOSING_FLAG & oldValue) {
					// 제약: 큐 삽입과 permit 발행 사이에 Close가 끼면 Drain 뒤에도 큐에 작업이 남을 수 있다.
					return;
				}
				if (m_semaphore.compare_exchange_weak(oldValue, oldValue + count, std::memory_order_acq_rel, std::memory_order_relaxed)) {
					if (count == 1) {
						m_semaphore.notify_one();
					}
					else {
						m_semaphore.notify_all();
					}
					return;
				}
			}
		}

		void Release() {
			Release(1);
		}
		bool Acquire() {
			while (true)
			{
				m_semaphore.wait(0, std::memory_order_relaxed); // permit이 없고 종료 전일 때만 대기한다.
				uint64_t oldValue = m_semaphore.load(std::memory_order_acquire);
				if ((oldValue & COUNT_MASK) > 0) {
					if constexpr (!Drain) {
						if (oldValue & CLOSING_FLAG)
							return false;
					}
					// 동기화: Release의 acq_rel과 happens-before를 만들어 큐 데이터를 안전하게 읽는다.
					if (m_semaphore.compare_exchange_weak(oldValue, oldValue - 1, std::memory_order_acquire, std::memory_order_relaxed)) {
						return true;
					}
				}
				else if (oldValue & CLOSING_FLAG) {
					return false;
				}
			}
		}

	private:
		std::atomic<uint64_t> m_semaphore{ 0 }; // 최상위 1비트는 종료 플래그, 하위 63비트는 permit 수
	};
}
