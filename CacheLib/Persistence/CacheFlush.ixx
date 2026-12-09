module;

#include <mutex>
#include <atomic>
#include <cstdint>
#include <memory>
#include <any>
#include <condition_variable>
#include <functional>
#include <thread>
#include <vector>
#include <External/mysqlconn/include/mysql/jdbc.h>
#include <utility>

export module Cache.Persistence.Flush;
import Cache.Initializer.Declaration;
import Base.RingQueue;
import Cache.DB.Worker;
import Cache.DB.Config;
import Cache.Config;
import Cache.Persistence.FlushCommand;
import Cache.Storage.Inventory;
import Cache.Storage.Currency;
import Cache.Storage;
import Core.LoggerGlobal;

export namespace Cache {
    class DBConnectinon;
    class CacheFlush {
        std::vector<std::thread> m_threads;
        std::mutex m_mutex;
        std::condition_variable m_cv;
        std::condition_variable m_drainCv;   // 큐가 비고 진행 중인 DBWrite도 없을 때 통지
        std::unique_ptr<Base::RingQueue<std::unique_ptr<FlushCommand>, FLUSH_QUEUE_SIZE>> m_flushQ = std::make_unique<Base::RingQueue<std::unique_ptr<FlushCommand>, FLUSH_QUEUE_SIZE>>();
        uint32_t m_inFlight = 0;             // pop 후 DBWrite 실행 중인 command 수
        std::function<void(uint64_t, uint64_t)> m_invFlushedFn;

        std::atomic<bool> m_running = false;
        DBConnectionPool<DBConnectionGame>* connectionPoolGame = nullptr;
        DBConnectionPool<DBConnectionBazaar>* connectionPoolBazaar = nullptr;
        CacheStorageInventory* cache_inventory = nullptr;
        CacheStorageCurrency* cache_currency = nullptr;
        void Initialize(DBConnectionPool<DBConnectionGame>* pg, DBConnectionPool<DBConnectionBazaar>* pb, CacheStorageInventory* c5, CacheStorageCurrency* c7);
        void Start();
        void SetInvFlushedFn(std::function<void(uint64_t, uint64_t)> f) {
            m_invFlushedFn = std::move(f);
        }
        bool IsReady() {
            if (connectionPoolGame == nullptr) {
                Core::sysLogger->LogError("CacheFlush", "connectionPoolGame not initialized", {{"func", __func__}});
                return false;
            }
            if (connectionPoolBazaar == nullptr) {
                Core::sysLogger->LogError("CacheFlush", "connectionPoolBazaar not initialized", {{"func", __func__}});
                return false;
            }
            if (cache_inventory == nullptr) {
                Core::sysLogger->LogError("CacheFlush", "cache_inventory not initialized", {{"func", __func__}});
                return false;
            }
            if (cache_currency == nullptr) {
                Core::sysLogger->LogError("CacheFlush", "cache_currency not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        void Stop();

        void DBWrite(FlushCommand* command);
        void FlushInventory(FlushCommand* command);
        bool ClaimPendingOutboxEvents(const InventoryKey& key, uint16_t shardIndex, const InventoryData& inventory);
        void FlushCurrency(FlushCommand* command);

        template<typename Storage, typename Key, typename Value>
        bool TryWriteStorage(const FlushCommand& command, Storage& storage, const Key& key,
            uint16_t shardIndex, Value& value)
            requires requires { storage.Rollback(shardIndex, key, command.generation); }
        {
            const auto stmtID = static_cast<uint16_t>(command.stmtID);
            auto conn = connectionPoolGame->AcquireScoped();
            if (!conn) {
                storage.Rollback(shardIndex, key, command.generation);
                Core::errorLogger->LogError("CacheFlush", "connection acquire failed",
                    {{"func", __func__}, {"stmtID", stmtID}, {"char_id", key.characterID}});
                return false;
            }

            int affectedRows;
            try {
                affectedRows = conn->ExecuteUpdate(command.stmtID, value, key.characterID);
            }
            catch (const sql::SQLException& e) {
                Core::errorLogger->LogError("CacheFlush", "DB write exception",
                    {{"func", __func__}, {"stmtID", stmtID}, {"code", e.getErrorCode()}, {"msg", e.what()}});
                storage.Rollback(shardIndex, key, command.generation);
                return false;
            }

            conn.reset();
            if (affectedRows <= 0) {
                storage.Rollback(shardIndex, key, command.generation);
                Core::errorLogger->LogInfo("CacheFlush", "DB write failed",
                    {{"func", __func__}, {"stmtID", stmtID}, {"char_id", key.characterID}});
                return false;
            }
            return true;
        }

        void ExecuteWrite(FlushCommand* command);
        void ThreadFunc();
        friend class Initializer;
    public:
        FlushEnqueueResult EnqueueFlushQ(std::unique_ptr<FlushCommand> c);
        // 큐가 비고 진행 중인 DBWrite도 끝날 때까지 블록한다.
        // 워커 스레드가 살아있는 동안(= Stop() 이전)에만 의미가 있다.
        void WaitUntilDrained();
    };
}
