module;

#include <limits>
#include <memory>
#include <utility>
#include <mutex>
#include <shared_mutex>
#include <tuple>
#include <functional>

module Cache.Storage.Currency;
import Cache.DB.Worker;
import Cache.DB.Config;
import Cache.DB.Queries;
import Cache.DB.StatementId;
import Cache.DB.IResultReader;
import Cache.Config;
import Cache.CoreConfig;
import Cache.Storage;
import Cache.Storage.Inventory;
import Cache.Storage.Currency;
import Cache.Persistence.FlushCommand;

namespace Cache {
    CACHE_STATUS CacheStorageCurrency::LoadFromDB(uint16_t shardIndex, const Key& key, bool claimed) {
        if (!claimed) {
            auto status = TrySetReading(shardIndex, key);
            if (status != CACHE_STATUS::EMPTY) return status;
        }

        const auto enqueueResult = dbWorker->Enqueue([=](DBConnectionGame* conn) {
            Result result;
            auto res = conn->ExecuteSelect(StatementId::SelectCurrency, key.characterID);
            if (!res) {
                CompleteLoad(shardIndex, key, nullptr);
                return;
            }
            // A successful empty SELECT is a new wallet. The normal UPSERT flush creates its row.
            result.data.gold = res->next() ? static_cast<uint64_t>(res->getUInt64("gold")) : 0;
            result.rollbackCnt = 0;
            CompleteLoad(shardIndex, key, &result);
            }, [this, shardIndex, key] { CompleteLoad(shardIndex, key, nullptr); });
        if (enqueueResult != DBEnqueueResult::Queued) {
            CompleteLoad(shardIndex, key, nullptr);
            return CACHE_STATUS::EMPTY;
        }
        return CACHE_STATUS::DB_READING;
    }

    CACHE_STATUS CacheStorageCurrency::GetOrLoad(uint16_t shardIndex, const Key& key, Result& outResult) {
        const auto status = TryGet(shardIndex, key, outResult);
        if (status != CACHE_STATUS::EMPTY)
            return status;

        return LoadFromDB(shardIndex, key) == CACHE_STATUS::AVAILABLE
            ? CACHE_STATUS::AVAILABLE : CACHE_STATUS::EMPTY;
    }

    CurrencyCacheItem CacheStorageCurrency::Getter(uint64_t characterID) {
        Result result;
        const auto status = GetOrLoad(characterID & SHARD_SIZE_MASK, Key{characterID}, result);
        if (status == CACHE_STATUS::DB_READING || status == CACHE_STATUS::EVICTING)
            result.status = status;
        return result;
    }

    std::tuple<CACHE_STATUS, uint64_t> CacheStorageCurrency::DepositLocked(uint16_t index, Key key, uint64_t gold) {
        auto& shard = m_shards[index];
        auto found = shard.cache_data.find(key);
        if (found == shard.cache_data.end()) return {CACHE_STATUS::EMPTY, 0};
        auto& entry = found->second;
        if (entry.status != CACHE_STATUS::AVAILABLE) return {entry.status, 0};
        if (gold > (std::numeric_limits<uint64_t>::max)() - entry.data.gold) return {CACHE_STATUS::BLOCKED, entry.data.gold};
        entry.data.gold += gold;
        MarkDirtyLocked(shard, key, entry);
        return {CACHE_STATUS::AVAILABLE, entry.data.gold};
    }

    void CacheStorageCurrency::GrantCurrency(uint64_t characterID, uint64_t gold,
        std::function<void(CACHE_STATUS, uint64_t)> completed) {
        const uint16_t index = characterID & SHARD_SIZE_MASK;
        auto& shard = m_shards[index];
        bool load = false;
        std::tuple<CACHE_STATUS, uint64_t> result{CACHE_STATUS::BLOCKED, 0};
        {
            std::lock_guard lock(shard.mutex);
            if (characterID != 0 && gold != 0) {
                auto found = shard.cache_data.find(Key{characterID});
                if (found == shard.cache_data.end() || found->second.status == CACHE_STATUS::DB_READING) {
                    pendingDeposits[index][characterID].push_back(PendingDeposit{.gold = gold, .completed = std::move(completed)});
                    load = found == shard.cache_data.end();
                    if (!load) return;
                    // Claim the read under the same lock as the pending deposit; no completion can miss it.
                    shard.cache_data[Key{characterID}].status = CACHE_STATUS::DB_READING;
                } else {
                    RestoreEvictingEntryLocked(shard, found->first, found->second);
                    result = DepositLocked(index, Key{characterID}, gold);
                }
            }
        }
        if (load) {
            Key key{characterID};
            LoadFromDB(index, key, true);
            return;
        }
        if (completed) completed(std::get<0>(result), std::get<1>(result));
    }

    void CacheStorageCurrency::CompleteLoad(uint16_t index, Key key, const Result* loaded) {
        std::vector<PendingDeposit> deposits;
        std::vector<std::tuple<CACHE_STATUS, uint64_t>> results;
        auto& shard = m_shards[index];
        {
            std::lock_guard lock(shard.mutex);
            ApplyLoadResultLocked(shard, key, loaded);
            if (auto pending = pendingDeposits[index].extract(key.characterID); pending) {
                deposits = std::move(pending.mapped());
                results.reserve(deposits.size());
                for (const auto& deposit : deposits)
                    results.push_back(loaded ? DepositLocked(index, key, deposit.gold)
                        : std::tuple<CACHE_STATUS, uint64_t>{CACHE_STATUS::EMPTY, 0});
            }
        }
        for (size_t i = 0; i < deposits.size(); ++i)
            if (deposits[i].completed) deposits[i].completed(std::get<0>(results[i]), std::get<1>(results[i]));
    }

    // res, gold
    std::tuple<CACHE_STATUS, uint64_t> CacheStorageCurrency::DepositCurrency(uint64_t characterID, uint64_t deposit) {

        const Key key{characterID};
        const uint16_t shardIndex = characterID & SHARD_SIZE_MASK;
        Result result;
        const auto status = GetOrLoad(shardIndex, key, result);
        if (status != CACHE_STATUS::AVAILABLE)
            return {status, 0};

        auto& shard = m_shards[shardIndex];
        std::unique_lock<std::mutex> lock(shard.mutex);
        return DepositLocked(shardIndex, key, deposit);
    }

    // res, gold
    std::tuple<CACHE_STATUS, uint64_t> CacheStorageCurrency::TryWithdrawCurrency(uint64_t characterID, uint64_t withdraw) {
        const Key key{characterID};
        const uint16_t shardIndex = characterID & SHARD_SIZE_MASK;
        Result result;
        const auto status = GetOrLoad(shardIndex, key, result);
        if (status != CACHE_STATUS::AVAILABLE)
            return {status, 0};

        auto& shard = m_shards[shardIndex];
        std::unique_lock<std::mutex> lock(shard.mutex);
        auto it = shard.cache_data.find(key);
        if (it == shard.cache_data.end())
            return { CACHE_STATUS::EMPTY, 0 };
        auto& res = it->second;

        if (res.status != CACHE_STATUS::AVAILABLE)
            return { res.status, 0 };

        CACHE_STATUS resStatus = CACHE_STATUS::AVAILABLE;
        if (res.data.gold < withdraw)
            return { CACHE_STATUS::BLOCKED, res.data.gold };
        
        res.data.gold -= withdraw;
        MarkDirtyLocked(shard, key, res);
        return { resStatus, res.data.gold };
    }

    std::unique_ptr<FlushCommand> CacheStorageCurrency::GetFlushCommand(Key key, Result result) {
        auto command = std::make_unique<FlushCommand>();
        command->stmtID = StatementId::UpsertCurrency;
        command->generation = result.flushGeneration;

        command->params.emplace_back(result.data.gold);
        command->params.emplace_back(key.characterID);
        return command;
    }
}
