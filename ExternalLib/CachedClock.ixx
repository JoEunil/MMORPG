module;

export module External.CachedClock;
import <atomic>;
import <chrono>;
import <stop_token>;
import <thread>;
import Core.Interface.ICachedClock;

export namespace External {
    class CachedClock final : public Core::ICachedClock {
        std::atomic<uint64_t> m_timeCache;
        std::jthread m_thread;

        static uint64_t NowMS() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
        }

    public:
        CachedClock() : m_timeCache(NowMS()), m_thread([this](std::stop_token stop) {
            while (!stop.stop_requested()) {
                m_timeCache.store(NowMS(), std::memory_order_relaxed);
                // Scheduling can make the update interval longer than 1ms.
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }) {}

        void Stop() {
            m_thread.request_stop();
            if (m_thread.joinable())
                m_thread.join();
        }

        CachedClock(const CachedClock&) = delete;
        CachedClock& operator=(const CachedClock&) = delete;
        CachedClock(CachedClock&&) = delete;
        CachedClock& operator=(CachedClock&&) = delete;

        uint64_t GetTimeMS() const override {
            return m_timeCache.load(std::memory_order_relaxed);
        }
    };
}
