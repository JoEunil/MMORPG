module;

#include <cstdint>

export module Cache.Persistence.Dispatcher;
import <thread>;
import <condition_variable>;
import <memory>;
import <chrono>;
import <algorithm>;
import <atomic>;
import <optional>;
import <utility>;
import <mutex>;
import Cache.Storage.Inventory;
import Cache.Storage.Currency;
import Cache.Persistence.IFlushQueue;
import Cache.Storage;
import Core.LoggerGlobal;
import Core.Interface.ICachedClock;

export namespace Cache {
    // 정책: 마지막 변경 후 30초가 지난 dirty 항목만 보낸다. 종료할 때는 시간과 상관없이 모두 보내고, 롤백 한도를 넘은 항목은 첫 회차에만 보낸다.
    class FlushDispatcher {
    public:
        FlushDispatcher(IFlushQueue& f, CacheStorageInventory& inventory, CacheStorageCurrency& currency, Core::ICachedClock& cl)
            : clock(cl), flush(f), cache_inventory(inventory), cache_currency(currency) {
            cache_inventory.SetFlushFn(
                [this](const InventoryKey& key, InventoryCacheItem& res)
                {
                    return flush.EnqueueFlushQ(cache_inventory.GetFlushCommand(key, res));
                }
            );
            cache_currency.SetFlushFn(
                [this](const CurrencyKey& key, CurrencyCacheItem& res)
                {
                    return flush.EnqueueFlushQ(CacheStorageCurrency::GetFlushCommand(key, res));
                }
            );
        }

        void Start() {
            m_running.store(true, std::memory_order_relaxed);
            m_thread = std::thread(&FlushDispatcher::ThreadFunc, this);
        }

        void Stop() {
            {
                std::lock_guard lock(m_waitMutex);
                if (!m_running.exchange(false, std::memory_order_relaxed))
                    return;
            }
            m_wake.notify_all();
            if (m_thread.joinable())
                m_thread.join();

            // 제약: flush 큐 크기가 정해져 있어 dirty 항목을 한 번에 다 넣지 못할 수 있고, 기록 중 CLAIM·head 갱신이 다시 dirty를 만든다. 그래서 큐를 비우고 넣기를 반복한다.
            flush.WaitUntilDrained();
            bool firstPass = true;
            while (true) {
                size_t queued = 0;
                cache_inventory.ForEachDirty([&](auto& key, auto& res) {
                    if (!firstPass && res.flush.rollbackCnt >= FLUSH_ROLLBACK_LIMIT) return false;
                    bool accepted = DirtyFlushInventory(key, res);
                    queued += accepted;
                    return accepted;
                });
                cache_currency.ForEachDirty([&](auto& key, auto& res) {
                    if (!firstPass && res.flush.rollbackCnt >= FLUSH_ROLLBACK_LIMIT) return false;
                    bool accepted = DirtyFlushCurrency(key, res);
                    queued += accepted;
                    return accepted;
                });
                if (queued == 0)
                    break;
                flush.WaitUntilDrained();
                firstPass = false;
            }
        }

        ~FlushDispatcher() {
            Stop();
        }

    private:
        Core::ICachedClock& clock;
        IFlushQueue& flush;
        CacheStorageInventory& cache_inventory;
        CacheStorageCurrency& cache_currency;
        std::thread m_thread;
        std::mutex m_waitMutex;
        std::condition_variable m_wake;
        std::atomic<bool> m_running = false;
        uint64_t m_minTime = 0; // ms

        bool DirtyFlushInventory(const InventoryKey& key, InventoryCacheItem& res) {
            if (m_running.load(std::memory_order_relaxed) && res.lastModified + 30000 > clock.GetTimeMS()) {
                m_minTime = std::min(m_minTime, res.lastModified + 30000);
                return false;
            }
            return flush.EnqueueFlushQ(cache_inventory.GetFlushCommand(key, res)) != FlushEnqueueResult::Failed;
        }

        bool DirtyFlushCurrency(const CurrencyKey& key, CurrencyCacheItem& res) {
            if (m_running.load(std::memory_order_relaxed) && res.lastModified + 30000 > clock.GetTimeMS()) {
                m_minTime = std::min(m_minTime, res.lastModified + 30000);
                return false;
            }
            return flush.EnqueueFlushQ(CacheStorageCurrency::GetFlushCommand(key, res)) != FlushEnqueueResult::Failed;
        }

        void ThreadFunc() {
            auto tid = std::this_thread::get_id();
            std::stringstream ss;
            ss << tid;
            Core::sysLogger->LogInfo("FlushDispatcher", "dispatcher thread started", {{"func", __func__}, {"threadID", ss.str()}});
            while (m_running.load(std::memory_order_relaxed)) {
                m_minTime = clock.GetTimeMS() + 30000;
                cache_inventory.ForEachDirty([this](const InventoryKey& key, InventoryCacheItem& res) { return DirtyFlushInventory(key, res); });
                cache_currency.ForEachDirty([this](const CurrencyKey& key, CurrencyCacheItem& res) { return DirtyFlushCurrency(key, res); });
                uint64_t now = clock.GetTimeMS();
                uint64_t sleepDuration = (m_minTime > now) ? (m_minTime - now) : 0;
                std::unique_lock lock(m_waitMutex);
                m_wake.wait_for(lock, std::chrono::milliseconds(sleepDuration),
                    [this] { return !m_running.load(std::memory_order_relaxed); });
            }
            Core::sysLogger->LogInfo("FlushDispatcher", "dispatcher thread stopped", {{"func", __func__}, {"threadID", ss.str()}});
        }
    };
}
