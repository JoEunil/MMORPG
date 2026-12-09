module;

#include <unordered_map>
#include <list>
#include <cstdint>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <algorithm>
#include <chrono>
#include <functional>
#include <deque>
#include <iterator>
#include <new>

export module Cache.Storage;
import Cache.Initializer;
import Cache.DB.Config;
import Cache.DB.Worker;
import Cache.Config;
import Core.Interface.ICachedClock;
import Core.LoggerGlobal;

export namespace Cache {
    enum class FlushEnqueueResult : uint8_t {
        Queued,
        Failed,
    };

    enum class CACHE_STATUS : uint8_t {
        AVAILABLE, // 0
        EVICTING, //  1
        DB_READING, // 2
        EMPTY, // 3
        BLOCKED, // 4
        DUPLICATED, // 5 - 이미 배송된 event. BLOCKED와 달리 재시도 불필요, 캐시 상태
    };
    template<typename T>
    struct CacheItem {
        uint64_t lastModified = 0;
        CACHE_STATUS status = CACHE_STATUS::EMPTY; // 0: available, 1:evicting, 2: DB reading, 3: Empty
        uint8_t rollbackCnt = 0;
        bool flushInFlight = false;
        uint64_t flushGeneration = 0;
        T data{};
    };

    template<typename Key, typename Result, typename KeyHash>
    struct alignas(std::hardware_destructive_interference_size) CacheShard {
        std::unordered_map<Key, Result, KeyHash> cache_data;
        std::list<Key> lru_list;
        std::unordered_map<Key, typename std::list<Key>::iterator, KeyHash> lru_pos;
        std::set<Key> dirty_list;
        uint64_t nextFlushGeneration = 0;

        std::mutex mutex;
    };

    template<typename Key, typename Result, typename KeyHash>
    class CacheStorage {
        void Initialize(DBWorker<DBConnectionGame>* d, Core::ICachedClock* clock);
        bool IsReady() {
            if (clock == nullptr) {
                Core::sysLogger->LogError("CacheStorage", "clock not initialized", {{"func", __func__}});
                return false;
            }
            if (!m_flushFn) {
                Core::sysLogger->LogError("CacheStorage", "m_flushFn not initialized", {{"func", __func__}});
                return false;
            }
            if (dbWorker == nullptr) {
                Core::sysLogger->LogError("CacheStorage", "dbWorker not initialized", {{"func", __func__}});
                return false;
            }
            return true;
        }
        friend class Initializer;
    protected:
        Core::ICachedClock* clock = nullptr;
        DBWorker<DBConnectionGame>* dbWorker = nullptr;
        std::deque<CacheShard<Key, Result, KeyHash>> m_shards;
        std::function<FlushEnqueueResult(const Key&, Result&)> m_flushFn;

        CACHE_STATUS TryGet(uint16_t shardIndex, const Key& key, Result& outResult);
        void InsertLocked(CacheShard<Key, Result, KeyHash>& shard, const Key& key, const Result& result);
        bool TryEvictAfterInsertLocked(CacheShard<Key, Result, KeyHash>& shard, const Key& insertedKey);

        CACHE_STATUS TrySetReading(uint16_t shardIndex, const Key& key);
        void ApplyLoadResultLocked(CacheShard<Key, Result, KeyHash>& shard, const Key& key, const Result* loaded);
        void MarkDirtyLocked(CacheShard<Key, Result, KeyHash>& shard, const Key& key, Result& result);
        FlushEnqueueResult QueueFlushLocked(CacheShard<Key, Result, KeyHash>& shard, const Key& key, Result& result);
        void RestoreEvictingEntryLocked(CacheShard<Key, Result, KeyHash>& shard, const Key& key, Result& result);

    public:
        virtual ~CacheStorage() = default;

        void SetFlushFn(std::function<FlushEnqueueResult(const Key&, Result&)> f) {
            m_flushFn = f;
        }
        void ForEachDirty(std::function<bool(const Key&, Result&)> fn);
        void Rollback(uint16_t shardIndex, const Key& key, uint64_t generation);
        void WriteDone(uint16_t shardIndex, const Key& key, uint64_t generation, bool retryClaim = false);

        virtual std::string ResultToString(const Key& key, const Result& result) {
            return "null";
        }
    };

}

namespace Cache {
    template<typename Key, typename Result, typename KeyHash>
    void CacheStorage<Key, Result, KeyHash>::Initialize(DBWorker<DBConnectionGame>* c, Core::ICachedClock* clock) {
        m_shards.resize(SHARD_SIZE);
        dbWorker = c;
        this->clock = clock;
    }

    template<typename Key, typename Result, typename KeyHash>
    CACHE_STATUS CacheStorage<Key, Result, KeyHash>::TryGet(uint16_t shardIndex, const Key& key, Result& outResult) {
        auto& shard = m_shards[shardIndex];
        std::lock_guard<std::mutex> lock(shard.mutex);
        auto it = shard.cache_data.find(key);
        if (it == shard.cache_data.end()) {
            return CACHE_STATUS::EMPTY;
        }
        if (it->second.status != CACHE_STATUS::AVAILABLE) {
            return it->second.status;
        }
        outResult = it->second;
        auto posIt = shard.lru_pos.find(key);
        if (posIt != shard.lru_pos.end()) {
            shard.lru_list.splice(shard.lru_list.begin(), shard.lru_list, posIt->second);
        }
        else {
            Core::errorLogger->LogError("CacheStorage", "AVAILABLE entry missing from lru_pos, re-registering", {{"func", __func__}});
            shard.lru_list.push_front(key);
            shard.lru_pos[key] = shard.lru_list.begin();
        }
        return CACHE_STATUS::AVAILABLE;
    }

    template<typename Key, typename Result, typename KeyHash>
    void CacheStorage<Key, Result, KeyHash>::InsertLocked(CacheShard<Key, Result, KeyHash>& shard, const Key& key, const Result& result) {
        auto [it, inserted] = shard.cache_data.try_emplace(key);
        if (!inserted && it->second.status != CACHE_STATUS::DB_READING) {
            return;
        }
        shard.lru_list.push_front(key);
        shard.lru_pos[key] = shard.lru_list.begin();

        auto& item = it->second;
        item.data = result.data;
        item.lastModified = clock->GetTimeMS();
        item.status = CACHE_STATUS::AVAILABLE;

        TryEvictAfterInsertLocked(shard, key);
    }

    template<typename Key, typename Result, typename KeyHash>
    bool CacheStorage<Key, Result, KeyHash>::TryEvictAfterInsertLocked(CacheShard<Key, Result, KeyHash>& shard, const Key& insertedKey) {
        if (shard.lru_list.size() < MAX_CACHE_SIZE)
            return true;

        const auto oldKey = shard.lru_list.back();
        const auto oldIt = shard.cache_data.find(oldKey);
        if (oldIt == shard.cache_data.end()) {
            Core::errorLogger->LogError("CacheStorage", "LRU eviction target missing from cache_data", {{"func", __func__}});
            shard.lru_pos.erase(oldKey);
            shard.lru_list.pop_back();
            return true;
        }

        auto& oldItem = oldIt->second;
        // An accepted snapshot owns the entry until its completion callback.
        if (oldItem.flushInFlight)
            return true;

        shard.lru_pos.erase(oldKey);
        shard.lru_list.pop_back();
        if (!shard.dirty_list.contains(oldKey)) {
            shard.cache_data.erase(oldIt);
            return true;
        }

        oldItem.status = CACHE_STATUS::EVICTING;
        if (QueueFlushLocked(shard, oldKey, oldItem) == FlushEnqueueResult::Queued) {
            // WriteDone can erase the evicting entry once its snapshot is written.
            shard.dirty_list.erase(oldKey);
            return true;
        }

        oldItem.status = CACHE_STATUS::AVAILABLE;
        shard.lru_list.push_back(oldKey);
        shard.lru_pos[oldKey] = std::prev(shard.lru_list.end());
        if (!(oldKey == insertedKey)) {
            const auto newPos = shard.lru_pos.find(insertedKey);
            if (newPos != shard.lru_pos.end()) {
                shard.lru_list.erase(newPos->second);
                shard.lru_pos.erase(newPos);
            }
            shard.dirty_list.erase(insertedKey);
            shard.cache_data.erase(insertedKey);
        }
        return false;
    }

    template<typename Key, typename Result, typename KeyHash>
    CACHE_STATUS CacheStorage<Key, Result, KeyHash>::TrySetReading(uint16_t shardIndex, const Key& key) {
        auto& shard = m_shards[shardIndex];
        std::lock_guard<std::mutex> lock(shard.mutex);
        auto [it, inserted] = shard.cache_data.try_emplace(key);
        if (!inserted) {
            return it->second.status;
        }
        it->second.status = CACHE_STATUS::DB_READING;
        return CACHE_STATUS::EMPTY; // 기존 READING 상태가 있어, EMPTY를 성공 상태로.
    }

    template<typename Key, typename Result, typename KeyHash>
    void CacheStorage<Key, Result, KeyHash>::ApplyLoadResultLocked(CacheShard<Key, Result, KeyHash>& shard, const Key& key, const Result* loaded) {
        if (loaded) {
            InsertLocked(shard, key, *loaded);
            return;
        }

        auto it = shard.cache_data.find(key);
        if (it != shard.cache_data.end() && it->second.status == CACHE_STATUS::DB_READING)
            shard.cache_data.erase(it);
    }

    template<typename Key, typename Result, typename KeyHash>
    void CacheStorage<Key, Result, KeyHash>::MarkDirtyLocked(CacheShard<Key, Result, KeyHash>& shard, const Key& key, Result& result) {
        result.lastModified = clock->GetTimeMS();
        shard.dirty_list.insert(key);
    }

    template<typename Key, typename Result, typename KeyHash>
    FlushEnqueueResult CacheStorage<Key, Result, KeyHash>::QueueFlushLocked(CacheShard<Key, Result, KeyHash>& shard, const Key& key, Result& result) {
        if (result.flushInFlight || !m_flushFn)
            return FlushEnqueueResult::Failed;
        result.flushGeneration = ++shard.nextFlushGeneration;
        result.flushInFlight = true;
        auto queued = m_flushFn(key, result);
        if (queued != FlushEnqueueResult::Queued)
            result.flushInFlight = false;
        return queued;
    }

    template<typename Key, typename Result, typename KeyHash>
    void CacheStorage<Key, Result, KeyHash>::ForEachDirty(std::function<bool(const Key&, Result&)> fn) {
        for (auto& shard : m_shards) {
            std::lock_guard<std::mutex> lock(shard.mutex);
            for (auto it = shard.dirty_list.begin(); it != shard.dirty_list.end(); ) {
                auto cacheIt = shard.cache_data.find(*it);
                if (cacheIt == shard.cache_data.end()) {
                    it = shard.dirty_list.erase(it);
                    continue;
                }

                auto& result = cacheIt->second;
                if (result.flushInFlight) {
                    ++it;
                    continue;
                }
                result.flushGeneration = ++shard.nextFlushGeneration;
                result.flushInFlight = true;
                if (fn(cacheIt->first, result)) {
                    it = shard.dirty_list.erase(it);
                } else {
                    result.flushInFlight = false;
                    it++;
                }
            }
        }
    }

    template<typename Key, typename Result, typename KeyHash>
    void CacheStorage<Key, Result, KeyHash>::RestoreEvictingEntryLocked(CacheShard<Key, Result, KeyHash>& shard, const Key& key, Result& result) {
        if (result.status != CACHE_STATUS::EVICTING)
            return;

        result.status = CACHE_STATUS::AVAILABLE;
        shard.lru_list.push_front(key);
        shard.lru_pos[key] = shard.lru_list.begin();
    }

    template<typename Key, typename Result, typename KeyHash>
    void CacheStorage<Key, Result, KeyHash>::Rollback(uint16_t shardIndex, const Key& key, uint64_t generation) {
        auto& shard = m_shards[shardIndex];
        std::lock_guard<std::mutex> lock(shard.mutex);
        auto it = shard.cache_data.find(key);
        if (it == shard.cache_data.end()) {
            Core::errorLogger->LogError("CacheStorage", "rollback target not found", {{"func", __func__}});
            return;
        }
        if (!it->second.flushInFlight || it->second.flushGeneration != generation)
            return;
        it->second.flushInFlight = false;
        it->second.rollbackCnt = static_cast<uint8_t>(std::min<int>(it->second.rollbackCnt + 1, 255));

        RestoreEvictingEntryLocked(shard, key, it->second);

        if (it->second.rollbackCnt >= 3) {
            Core::errorLogger->LogError("CacheStorage", "rollback limit exceeded", {{"func", __func__}, {"detail", ResultToString(it->first, it->second)}});
            // 즉시 재시도 중단 — 데이터는 버리지 않고 다음 dirty flush pass에 위임한다.
            shard.dirty_list.insert(key);
            return;
        }
        if (QueueFlushLocked(shard, key, it->second) == FlushEnqueueResult::Failed)
            shard.dirty_list.insert(key);
        else
            shard.dirty_list.erase(key); // retry snapshot includes all mutations so far

    }

    template<typename Key, typename Result, typename KeyHash>
    void CacheStorage<Key, Result, KeyHash>::WriteDone(uint16_t shardIndex, const Key& key, uint64_t generation, bool retryClaim) {
        auto& shard = m_shards[shardIndex];
        std::lock_guard<std::mutex> lock(shard.mutex);
        auto it = shard.cache_data.find(key);
        if (it == shard.cache_data.end())
            return;

        if (!it->second.flushInFlight || it->second.flushGeneration != generation)
            return;
        it->second.flushInFlight = false;
        it->second.rollbackCnt = retryClaim ? static_cast<uint8_t>(std::min<int>(it->second.rollbackCnt + 1, 255)) : 0;
        if (retryClaim) {
            shard.dirty_list.insert(key);
            RestoreEvictingEntryLocked(shard, key, it->second);
        }

        // evicting 중인 것만 삭제
        if (it->second.status == CACHE_STATUS::EVICTING && !shard.lru_pos.contains(key) && !shard.dirty_list.contains(key)) {
            shard.cache_data.erase(it);
        }
    }
}
