module;

#include <cstdint>
#include <External/mysqlconn/include/mysql/jdbc.h>

export module Cache.Persistence.Flush;
import <mutex>;
import <atomic>;
import <memory>;
import <any>;
import <condition_variable>;
import <functional>;
import <thread>;
import <vector>;
import <utility>;
import Core.Interface.IItemData;
import Cache.Persistence.IFlushQueue;
import Base.Queue.Ring;
import Cache.DB.Worker;
import Cache.DB.Config;
import Cache.DB.Connection;
import Cache.Config;
import Cache.Persistence.FlushCommand;
import Cache.Storage.Inventory;
import Cache.Storage.Currency;
import Cache.Storage;
import Core.LoggerGlobal;

export namespace Cache {
    // 정책: 실패한 기록은 같은 세대로 롤백해 캐시가 다시 보내게 한다. 인벤토리는 저장이 끝난 뒤 outbox CLAIM을 하고, 실패한 CLAIM은 다음 flush에서 다시 한다.
    // 동기화: m_mutex가 큐와 m_inFlight를 보호한다. DB 쓰기는 락 밖에서 한다.
    class CacheFlush : public IFlushQueue {
        std::vector<std::thread> m_threads;
        std::mutex m_mutex;
        std::condition_variable m_cv;
        std::condition_variable m_drainCv; // 큐가 비고 실행 중인 기록도 없을 때 깨운다.
        std::unique_ptr<Base::RingQueue<std::unique_ptr<FlushCommand>, FLUSH_QUEUE_SIZE>> m_flushQ = std::make_unique<Base::RingQueue<std::unique_ptr<FlushCommand>, FLUSH_QUEUE_SIZE>>();
        uint32_t m_inFlight = 0; // 큐에서 꺼내 실행 중인 명령 수
        const std::function<void(uint64_t, uint64_t)> m_invFlushedFn;

        std::atomic<bool> m_running = false;
        DBConnectionPool<DBConnectionGame>& connectionPoolGame;
        DBConnectionPool<DBConnectionBazaar>& connectionPoolBazaar;
        CacheStorageInventory& cache_inventory;
        CacheStorageCurrency& cache_currency;
        const Core::IItemData& items;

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
            auto conn = connectionPoolGame.AcquireScoped();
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
    public:
        // invFlushedFn(characterID, flushedLsn): 인벤토리 저장이 끝나면 WAL에 알린다.
        CacheFlush(DBConnectionPool<DBConnectionGame>& pg, DBConnectionPool<DBConnectionBazaar>& pb,
            CacheStorageInventory& inventory, CacheStorageCurrency& currency,
            const Core::IItemData& items, std::function<void(uint64_t, uint64_t)> invFlushedFn)
            : m_invFlushedFn(std::move(invFlushedFn)), connectionPoolGame(pg), connectionPoolBazaar(pb),
              cache_inventory(inventory), cache_currency(currency), items(items) {}
        void Start();
        void Stop();
        FlushEnqueueResult EnqueueFlushQ(std::unique_ptr<FlushCommand> c) override;
        void WaitUntilDrained() override;
    };
}
