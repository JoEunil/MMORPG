export module Base.SpinLockGuard;
import <atomic>;

export namespace Base {
	// 정책: 락을 얻을 때까지 스핀하고, 스코프를 벗어나면 락을 해제한다.
	class SpinLockGuard {
	public:
		SpinLockGuard(const SpinLockGuard&) = delete;
		SpinLockGuard& operator=(const SpinLockGuard&) = delete;
		SpinLockGuard(SpinLockGuard&&) = delete;
		SpinLockGuard& operator=(SpinLockGuard&&) = delete;

		explicit SpinLockGuard(std::atomic_flag& lo) : lock(lo)
		{
			while (lock.test_and_set(std::memory_order_acquire)) {} // 이미 잠겨 있었으면 재시도하고, 풀려 있었으면 이 호출로 락을 얻는다.
		}
		~SpinLockGuard()
		{
			lock.clear(std::memory_order_release);
		}

	private:
		std::atomic_flag& lock;
	};
}
