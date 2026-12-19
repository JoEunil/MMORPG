module;


export module Cache.Storage.Currency;
import <tuple>;
import <memory>;
import <array>;
import <vector>;
import <functional>;
import <string>;
import Cache.Config;
import Cache.Storage;
import Cache.Persistence.FlushCommand;
import Cache.DB.Config;
import Cache.DB.Connection;
import Cache.DB.IWorker;
import Core.Interface.ICachedClock;

export namespace Cache {
    struct CurrencyData {
        uint64_t gold;
    };

    struct CurrencyKey {
        uint64_t characterID;
        bool operator==(const CurrencyKey& other) const noexcept {
            return characterID == other.characterID;
        }
        bool operator<(const CurrencyKey& other) const noexcept {
            return characterID < other.characterID;
        }
    };
    struct CurrencyKeyHash {
        std::size_t operator()(const CurrencyKey& key) const noexcept {
            return std::hash<uint64_t>()(key.characterID);
        }
    };

    using CurrencyCacheItem = CacheItem<CurrencyData>;
    using CurrencyRead = CacheRead<CurrencyData>;

    struct CurrencyResult {
        CACHE_STATUS status;
        uint64_t gold; // 처리 후 잔액
    };

    class CacheStorageCurrency : public CacheStorage<CurrencyKey, CurrencyCacheItem, CurrencyKeyHash> {
        using Key = CurrencyKey;
        using KeyHash = CurrencyKeyHash;
        using Result = CurrencyCacheItem;
        CurrencyRead GetOrLoad(uint16_t shardIndex, const Key& key);
        CACHE_STATUS LoadFromDB(uint16_t shardIndex, const Key& key);
        CACHE_STATUS StartLoad(uint16_t shardIndex, const Key& key);
        struct PendingDeposit {
            uint64_t gold;
            std::function<void(CurrencyResult)> completed;
        };
        std::array<std::unordered_map<uint64_t, std::vector<PendingDeposit>>, SHARD_SIZE> pendingDeposits;
        CurrencyResult DepositLocked(uint16_t index, Key key, uint64_t gold);
        void CompleteLoad(uint16_t index, Key key, const Result* loaded);
    public:
        CacheStorageCurrency(IDBWorker<DBConnectionGame>& worker, Core::ICachedClock& clock)
            : CacheStorage<CurrencyKey, CurrencyCacheItem, CurrencyKeyHash>(worker, clock) {
        }
        CurrencyRead Getter(uint64_t characterID);
        void GrantCurrency(uint64_t characterID, uint64_t gold, std::function<void(CurrencyResult)> completed);
        CurrencyResult DepositCurrency(uint64_t characterID, uint64_t deposit);
        CurrencyResult TryWithdrawCurrency(uint64_t characterID, uint64_t withdraw);
        static std::unique_ptr<FlushCommand> GetFlushCommand(Key key, Result result);
    };
}
