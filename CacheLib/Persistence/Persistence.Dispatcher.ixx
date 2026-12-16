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
    class FlushDispatcher {
        Core::ICachedClock& clock;
        IFlushQueue& flush;
        CacheStorageInventory& cache_inventory;
        CacheStorageCurrency& cache_currency;
        std::thread m_thread;
        std::mutex m_waitMutex;
        std::condition_variable m_wake;
        std::atomic<bool> m_running = false;
        uint64_t m_minTime; // ms

        bool DirtyFlush5(const InventoryKey& key, InventoryCacheItem& res) {
            if (m_running.load(std::memory_order_relaxed) && res.lastModified + 30000 > clock.GetTimeMS()) {
                m_minTime = std::min(m_minTime, res.lastModified + 30000);
                return false;
            }
            return flush.EnqueueFlushQ(CacheStorageInventory::GetFlushCommand(key, res)) != FlushEnqueueResult::Failed;
        }

        bool DirtyFlush7(const CurrencyKey& key, CurrencyCacheItem& res) {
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
                cache_inventory.ForEachDirty([this](const InventoryKey& key, InventoryCacheItem& res) { return DirtyFlush5(key, res); });
                cache_currency.ForEachDirty([this](const CurrencyKey& key, CurrencyCacheItem& res) { return DirtyFlush7(key, res); });
                uint64_t now = clock.GetTimeMS();
                uint64_t sleepDuration = (m_minTime > now) ? (m_minTime - now) : 0;
                std::unique_lock lock(m_waitMutex);
                m_wake.wait_for(lock, std::chrono::milliseconds(sleepDuration),
                    [this] { return !m_running.load(std::memory_order_relaxed); });
            }
            Core::sysLogger->LogInfo("FlushDispatcher", "dispatcher thread stopped", {{"func", __func__}, {"threadID", ss.str()}});
        }

    public:
        FlushDispatcher(IFlushQueue& f, CacheStorageInventory& inventory, CacheStorageCurrency& currency, Core::ICachedClock& cl)
            : clock(cl), flush(f), cache_inventory(inventory), cache_currency(currency) {
            cache_inventory.SetFlushFn(
                [this](const InventoryKey& key, InventoryCacheItem& res)
                {
                    return flush.EnqueueFlushQ(CacheStorageInventory::GetFlushCommand(key, res));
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

            // No business producers remain. Drain, then dispatch in batches: the
            // bounded queue may not fit all dirty entries in a single pass.
            // Claim/head updates can also become dirty while a batch is written.
            flush.WaitUntilDrained();
            bool firstPass = true;
            for (;;) {
                size_t queued = 0;
                cache_inventory.ForEachDirty([&](auto& key, auto& res) {
                    if (!firstPass && res.rollbackCnt >= 3) return false;
                    bool accepted = DirtyFlush5(key, res);
                    queued += accepted;
                    return accepted;
                });
                cache_currency.ForEachDirty([&](auto& key, auto& res) {
                    if (!firstPass && res.rollbackCnt >= 3) return false;
                    bool accepted = DirtyFlush7(key, res);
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
    };
}
