module;


module Cache.Storage.Currency;
import <limits>;
import <memory>;
import <utility>;
import <mutex>;
import <functional>;
import Cache.DB.IWorker;
import Cache.DB.Config;
import Cache.DB.Connection;
import Cache.DB.StatementId;
import Cache.DB.IResultReader;
import Cache.Config;
import Cache.Storage;
import Cache.Storage.Currency;
import Cache.Persistence.FlushCommand;

namespace Cache {
    CACHE_STATUS CacheStorageCurrency::LoadFromDB(uint16_t shardIndex, const Key& key) {
        switch (BeginLoad(shardIndex, key)) {
        case LoadClaim::Reading: return CACHE_STATUS::DB_READING;
        case LoadClaim::Present: return CACHE_STATUS::AVAILABLE;
        case LoadClaim::Claimed: break;
        }
        return StartLoad(shardIndex, key);
    }

    CACHE_STATUS CacheStorageCurrency::StartLoad(uint16_t shardIndex, const Key& key) {
        const auto enqueueResult = dbWorker.Enqueue([=](DBConnectionGame* conn) {
            Result result;
            auto res = conn->ExecuteSelect(StatementId::SelectCurrency, key.characterID);
            if (!res) {
                CompleteLoad(shardIndex, key, nullptr);
                return;
            }
            // 제약: 행이 없는 조회 성공은 새 지갑이다. 행은 이후 UPSERT flush가 만든다.
            result.data.gold = res->next() ? static_cast<uint64_t>(res->getUInt64("gold")) : 0;
            CompleteLoad(shardIndex, key, &result);
            }, [this, shardIndex, key] { CompleteLoad(shardIndex, key, nullptr); });
        if (enqueueResult != DBEnqueueResult::Queued) {
            CompleteLoad(shardIndex, key, nullptr);
            return CACHE_STATUS::EMPTY;
        }
        return CACHE_STATUS::DB_READING;
    }

    CurrencyRead CacheStorageCurrency::GetOrLoad(uint16_t shardIndex, const Key& key) {
        const auto read = TryGet(shardIndex, key);
        if (read.status != CACHE_STATUS::EMPTY)
            return read;

        const auto status = LoadFromDB(shardIndex, key);
        return status == CACHE_STATUS::AVAILABLE ? TryGet(shardIndex, key) : CurrencyRead{.status = status};
    }

    CurrencyRead CacheStorageCurrency::Getter(uint64_t characterID) {
        return GetOrLoad(characterID & SHARD_SIZE_MASK, Key{characterID});
    }

    CurrencyResult CacheStorageCurrency::DepositLocked(uint16_t index, Key key, uint64_t gold) {
        auto& shard = m_shards[index];
        auto found = shard.cache_data.find(key);
        if (found == shard.cache_data.end()) return {CACHE_STATUS::EMPTY, 0};
        auto& entry = found->second;
        if (entry.state != EntryState::Available) return {ToStatus(entry.state), 0};
        if (gold > std::numeric_limits<uint64_t>::max() - entry.data.gold) return {CACHE_STATUS::BLOCKED, entry.data.gold};
        entry.data.gold += gold;
        MarkDirtyLocked(shard, key, entry);
        return {CACHE_STATUS::AVAILABLE, entry.data.gold};
    }

    void CacheStorageCurrency::GrantCurrency(uint64_t characterID, uint64_t gold,
        std::function<void(CurrencyResult)> completed) {
        const uint16_t index = characterID & SHARD_SIZE_MASK;
        auto& shard = m_shards[index];
        bool load = false;
        CurrencyResult result{CACHE_STATUS::BLOCKED, 0};
        {
            std::lock_guard lock(shard.mutex);
            if (characterID != 0 && gold != 0) {
                const Key key{characterID};
                // 제약: 대기 입금 등록과 읽기 선점을 같은 락 안에서 해야 로드 완료가 대기 입금을 놓치지 않는다.
                const auto claim = BeginLoadLocked(shard, key);
                if (claim == LoadClaim::Present) {
                    RestoreEvictingEntryLocked(shard, key, shard.cache_data.find(key)->second);
                    result = DepositLocked(index, key, gold);
                } else {
                    pendingDeposits[index][characterID].push_back(PendingDeposit{.gold = gold, .completed = std::move(completed)});
                    if (claim == LoadClaim::Reading) return;
                    load = true;
                }
            }
        }
        if (load) {
            StartLoad(index, Key{characterID});
            return;
        }
        if (completed) completed(result);
    }

    void CacheStorageCurrency::CompleteLoad(uint16_t index, Key key, const Result* loaded) {
        std::vector<PendingDeposit> deposits;
        std::vector<CurrencyResult> results;
        auto& shard = m_shards[index];
        {
            std::lock_guard lock(shard.mutex);
            ApplyLoadResultLocked(shard, key, loaded);
            if (auto pending = pendingDeposits[index].extract(key.characterID); pending) {
                deposits = std::move(pending.mapped());
                results.reserve(deposits.size());
                for (const auto& deposit : deposits)
                    results.push_back(loaded ? DepositLocked(index, key, deposit.gold)
                        : CurrencyResult{CACHE_STATUS::EMPTY, 0});
            }
        }
        for (size_t i = 0; i < deposits.size(); ++i)
            if (deposits[i].completed) deposits[i].completed(results[i]);
    }

    CurrencyResult CacheStorageCurrency::DepositCurrency(uint64_t characterID, uint64_t deposit) {
        const Key key{characterID};
        const uint16_t shardIndex = characterID & SHARD_SIZE_MASK;
        const auto status = GetOrLoad(shardIndex, key).status;
        if (status != CACHE_STATUS::AVAILABLE)
            return {status, 0};

        auto& shard = m_shards[shardIndex];
        std::unique_lock<std::mutex> lock(shard.mutex);
        return DepositLocked(shardIndex, key, deposit);
    }

    CurrencyResult CacheStorageCurrency::TryWithdrawCurrency(uint64_t characterID, uint64_t withdraw) {
        const Key key{characterID};
        const uint16_t shardIndex = characterID & SHARD_SIZE_MASK;
        const auto status = GetOrLoad(shardIndex, key).status;
        if (status != CACHE_STATUS::AVAILABLE)
            return {status, 0};

        auto& shard = m_shards[shardIndex];
        std::unique_lock<std::mutex> lock(shard.mutex);
        auto it = shard.cache_data.find(key);
        if (it == shard.cache_data.end())
            return { CACHE_STATUS::EMPTY, 0 };
        auto& res = it->second;

        if (res.state != EntryState::Available)
            return { ToStatus(res.state), 0 };

        if (res.data.gold < withdraw)
            return { CACHE_STATUS::BLOCKED, res.data.gold };

        res.data.gold -= withdraw;
        MarkDirtyLocked(shard, key, res);
        return { CACHE_STATUS::AVAILABLE, res.data.gold };
    }

    std::unique_ptr<FlushCommand> CacheStorageCurrency::GetFlushCommand(Key key, Result result) {
        auto command = std::make_unique<FlushCommand>();
        command->stmtID = StatementId::UpsertCurrency;
        command->generation = result.flush.generation;

        command->params.emplace_back(result.data.gold);
        command->params.emplace_back(key.characterID);
        return command;
    }
}
