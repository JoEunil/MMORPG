module;


module Cache.Persistence.Flush;
import <format>;
import <chrono>;
import <any>;
import <thread>;
import <mutex>;
import <condition_variable>;
import <memory>;
import <sstream>;
import <exception>;
import <utility>;
import <vector>;
import Cache.Storage;
import Cache.Config;
import Cache.Persistence.FlushCommand;
import Cache.Storage.Inventory;
import Cache.Storage.Currency;
import Cache.DB.Worker;
import Cache.DB.Config;
import Cache.DB.StatementId;
import Core.LoggerGlobal;

namespace Cache {
    void CacheFlush::ExecuteWrite(FlushCommand* command) {
        try {
            DBWrite(command);
            return;
        }
        catch (const std::exception& e) {
            Core::errorLogger->LogError("CacheFlush", "flush command failed", {{"func", __func__}, {"msg", e.what()}});
        }
        catch (...) {
            Core::errorLogger->LogError("CacheFlush", "flush command failed with unknown exception", {{"func", __func__}});
        }
        // 제약: 예외로 끝난 기록도 같은 세대로 롤백해야 in-flight가 풀리고 최신 캐시 상태가 다시 flush된다.
        if (command->params.size() > 1) {
            if (const auto* id = std::any_cast<uint64_t>(&command->params[1])) {
                if (command->stmtID == StatementId::UpdateInventory)
                    cache_inventory.Rollback(*id & SHARD_SIZE_MASK, InventoryKey{ *id }, command->generation);
                else if (command->stmtID == StatementId::UpsertCurrency)
                    cache_currency.Rollback(*id & SHARD_SIZE_MASK, CurrencyKey{ *id }, command->generation);
            }
        }
    }

    void CacheFlush::DBWrite(FlushCommand* command) {
        switch (command->stmtID) {
        case StatementId::UpdateInventory:
            FlushInventory(command);
            break;
        case StatementId::UpsertCurrency:
            FlushCurrency(command);
            break;
        default:
            break;
        }
    }

    void CacheFlush::ThreadFunc() {
        auto tid = std::this_thread::get_id();
        std::stringstream ss;
        ss << tid;
        Core::sysLogger->LogInfo("CacheFlush", "flush thread started", {{"func", __func__}, {"threadID", ss.str()}});
        while (m_running.load(std::memory_order_relaxed)) {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_cv.wait(lock,[&] {return !m_running || !m_flushQ->empty();});
            if (!m_running.load(std::memory_order_relaxed))
                break;
            std::unique_ptr<FlushCommand> work;
            while (m_flushQ->pop(work)) {
                ++m_inFlight;
                lock.unlock();
                ExecuteWrite(work.get());
                lock.lock();
                --m_inFlight;
                // 제약: 기록 중 Rollback이 큐에 다시 넣을 수 있어 큐와 실행 중 개수를 함께 확인한다.
                if (m_flushQ->empty() && m_inFlight == 0)
                    m_drainCv.notify_all();
            }
        }
        Core::sysLogger->LogInfo("CacheFlush", "flush thread stopped", {{"func", __func__}, {"threadID", ss.str()}});
    }

    void CacheFlush::WaitUntilDrained() {
        std::unique_lock<std::mutex> lock(m_mutex);
        if (!m_running.load(std::memory_order_relaxed))
            return; // 남은 작업은 Stop()이 처리한다.
        m_drainCv.wait(lock, [&] { return m_flushQ->empty() && m_inFlight == 0; });
    }

    void CacheFlush::Start() {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_threads.resize(FLUSH_THREADPOOL_SIZE);
        m_running.store(true, std::memory_order_relaxed);
        for (int i = 0; i < FLUSH_THREADPOOL_SIZE; i++)
        {
            m_threads[i] = std::thread(&CacheFlush::ThreadFunc, this);
        }
    }

    void CacheFlush::Stop() {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_running.store(false, std::memory_order_relaxed);
        }
        m_cv.notify_all();

        for (auto& t : m_threads) {
            if (t.joinable())
                t.join();
        }

        std::unique_ptr<FlushCommand> work;
        while (m_flushQ->pop(work)) {
            ExecuteWrite(work.get());
        }
    }

    FlushEnqueueResult CacheFlush::EnqueueFlushQ(std::unique_ptr<FlushCommand> command) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_flushQ->push(std::move(command))) {
                m_cv.notify_one();
                return FlushEnqueueResult::Queued;
            }
        }
        if (command != nullptr) Core::errorLogger->LogError("CacheFlush", "queue full", {{"func", __func__}, {"stmtID", static_cast<uint16_t>(command->stmtID)}});
        return FlushEnqueueResult::Failed;
    }
}
