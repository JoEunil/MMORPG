module;

#include <cstddef>
#include <cstdint>

export module Cache.Storage;
import <unordered_map>;
import <list>;
import <mutex>;
import <set>;
import <algorithm>;
import <functional>;
import <deque>;
import <new>;
import <string>;
import Cache.DB.Connection;
import Cache.DB.IWorker;
import Cache.Config;
import Core.Interface.ICachedClock;
import Core.LoggerGlobal;

export namespace Cache {
    enum class FlushEnqueueResult : uint8_t {
        Queued,
        Failed,
    };

    enum class CACHE_STATUS : uint8_t {
        AVAILABLE,
        EVICTING,
        DB_READING,
        EMPTY,
        BLOCKED,
        DUPLICATED, // 이미 처리된 이벤트. BLOCKED와 달리 재시도하지 않는다.
    };

    enum class EntryState : uint8_t {
        Reading,
        Available,
        Evicting, // LRU에서 빠졌고, 기록이 끝나면 지운다.
    };

    constexpr CACHE_STATUS ToStatus(EntryState state) {
        switch (state) {
        case EntryState::Reading: return CACHE_STATUS::DB_READING;
        case EntryState::Evicting: return CACHE_STATUS::EVICTING;
        default: return CACHE_STATUS::AVAILABLE;
        }
    }

    enum class LoadClaim : uint8_t {
        Claimed, // 이 호출자가 DB 읽기를 맡는다.
        Reading,
        Present,
    };

    template<typename T>
    struct CacheRead {
        CACHE_STATUS status = CACHE_STATUS::EMPTY;
        T data{};
    };

    // 정책: 키마다 기록 중인 스냅샷은 하나뿐이며, 세대 번호가 같은 완료·롤백만 받아들인다.
    struct FlushState {
        bool inFlight = false;
        uint64_t generation = 0;
        uint8_t rollbackCnt = 0;

        void Begin(uint64_t nextGeneration) {
            inFlight = true;
            generation = nextGeneration;
        }
        void Cancel() { inFlight = false; }
        bool IsCurrent(uint64_t completed) const { return inFlight && generation == completed; }
        void Succeed() {
            inFlight = false;
            rollbackCnt = 0;
        }
        void Fail() {
            inFlight = false;
            rollbackCnt = static_cast<uint8_t>(std::min<int>(rollbackCnt + 1, 255));
        }
    };

    template<typename T>
    struct CacheItem {
        uint64_t lastModified = 0;
        EntryState state = EntryState::Reading;
        FlushState flush;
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

    // 정책: 샤드별 크기 한도는 느슨하다. 기록 중인 항목은 건너뛰며 한도 아래로 정리하고, 내보낼 수 없으면 다음 삽입에서 다시 시도한다. 새 항목은 지우지 않는다.
    // 정책: dirty 항목은 기록이 끝날 때까지 EVICTING으로 남긴다. 롤백이 FLUSH_ROLLBACK_LIMIT번 이어지면 다음 주기 flush로 미룬다.
    // 동기화: 샤드마다 자기 mutex로 보호한다.
    template<typename Key, typename Result, typename KeyHash>
    class CacheStorage {
    protected:
        using Shard = CacheShard<Key, Result, KeyHash>;
        using Value = decltype(Result::data);
        using Read = CacheRead<Value>;

        // 동기화: 살아 있는 동안 한 키의 샤드 락을 잡는다. 같은 샤드의 Access를 안에서 또 만들면 교착된다.
        class Access {
        public:
            Access(CacheStorage& storage, uint16_t shardIndex, const Key& key)
                : m_storage(storage), m_shard(storage.m_shards[shardIndex]), m_lock(m_shard.mutex), m_key(key) {}

            const Key& GetKey() const { return m_key; }
            CACHE_STATUS Status() const {
                const auto* item = Find();
                return item ? ToStatus(item->state) : CACHE_STATUS::EMPTY;
            }
            Value* Available() {
                auto* item = Find();
                return item && item->state == EntryState::Available ? &item->data : nullptr;
            }
            LoadClaim BeginLoad() { return m_storage.BeginLoadLocked(m_shard, m_key); }
            void ApplyLoadResult(const Value* loaded) { m_storage.ApplyLoadResultLocked(m_shard, m_key, loaded); }
            bool InsertDirty(const Value& value) { return m_storage.InsertLocked(m_shard, m_key, value, true); }
            void MarkDirty() {
                if (auto* item = Find())
                    m_storage.MarkDirtyLocked(m_shard, m_key, *item);
            }
            void RestoreEvicting() {
                if (auto* item = Find())
                    m_storage.RestoreEvictingEntryLocked(m_shard, m_key, *item);
            }

        private:
            Result* Find() const {
                const auto found = m_shard.cache_data.find(m_key);
                return found == m_shard.cache_data.end() ? nullptr : &found->second;
            }

            CacheStorage& m_storage;
            Shard& m_shard;
            std::unique_lock<std::mutex> m_lock;
            Key m_key;
        };

        Core::ICachedClock& clock;
        IDBWorker<DBConnectionGame>& dbWorker;

        Access Lock(uint16_t shardIndex, const Key& key) { return Access(*this, shardIndex, key); }
        Read TryGet(uint16_t shardIndex, const Key& key);
        LoadClaim BeginLoad(uint16_t shardIndex, const Key& key);
        const Shard& ShardView(uint16_t shardIndex) const { return m_shards[shardIndex]; }

    private:
        std::deque<Shard> m_shards;
        std::function<FlushEnqueueResult(const Key&, Result&)> m_flushFn;
        const size_t m_maxEntries;

        bool InsertLocked(Shard& shard, const Key& key, const Value& value, bool dirty);
        void EvictOverflowLocked(Shard& shard, const Key& insertedKey);
        LoadClaim BeginLoadLocked(Shard& shard, const Key& key);
        void ApplyLoadResultLocked(Shard& shard, const Key& key, const Value* loaded);
        void MarkDirtyLocked(Shard& shard, const Key& key, Result& result);
        void RestoreEvictingEntryLocked(Shard& shard, const Key& key, Result& result);

        template<typename Submit>
        bool SubmitFlushLocked(Shard& shard, const Key& key, Result& result, Submit&& submit);
        bool QueueFlushLocked(Shard& shard, const Key& key, Result& result);

    public:
        CacheStorage(IDBWorker<DBConnectionGame>& worker, Core::ICachedClock& cachedClock, size_t maxEntries = MAX_CACHE_SIZE)
            : clock(cachedClock), dbWorker(worker), m_shards(SHARD_SIZE), m_maxEntries(maxEntries) {
        }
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
    auto CacheStorage<Key, Result, KeyHash>::TryGet(uint16_t shardIndex, const Key& key) -> Read {
        auto& shard = m_shards[shardIndex];
        std::lock_guard<std::mutex> lock(shard.mutex);
        auto it = shard.cache_data.find(key);
        if (it == shard.cache_data.end()) {
            return Read{};
        }
        if (it->second.state != EntryState::Available) {
            return Read{.status = ToStatus(it->second.state)};
        }
        const Read read{.status = CACHE_STATUS::AVAILABLE, .data = it->second.data};
        auto posIt = shard.lru_pos.find(key);
        if (posIt != shard.lru_pos.end()) {
            shard.lru_list.splice(shard.lru_list.begin(), shard.lru_list, posIt->second);
        }
        else {
            Core::errorLogger->LogError("CacheStorage", "AVAILABLE entry missing from lru_pos, re-registering", {{"func", __func__}});
            shard.lru_list.push_front(key);
            shard.lru_pos[key] = shard.lru_list.begin();
        }
        return read;
    }

    template<typename Key, typename Result, typename KeyHash>
    bool CacheStorage<Key, Result, KeyHash>::InsertLocked(Shard& shard, const Key& key, const Value& value, bool dirty) {
        auto [it, inserted] = shard.cache_data.try_emplace(key);
        if (!inserted && it->second.state != EntryState::Reading) {
            return false;
        }
        shard.lru_list.push_front(key);
        shard.lru_pos[key] = shard.lru_list.begin();

        auto& item = it->second;
        item.data = value;
        item.lastModified = clock.GetTimeMS();
        item.state = EntryState::Available;
        if (dirty)
            shard.dirty_list.insert(key);

        EvictOverflowLocked(shard, key);
        return true;
    }

    template<typename Key, typename Result, typename KeyHash>
    void CacheStorage<Key, Result, KeyHash>::EvictOverflowLocked(Shard& shard, const Key& insertedKey) {
        auto candidate = shard.lru_list.end();
        for (size_t inspected = 0; shard.lru_list.size() > m_maxEntries && inspected < EVICT_SCAN_LIMIT; ++inspected) {
            --candidate;
            const Key key = *candidate;
            if (key == insertedKey)
                return;

            const auto found = shard.cache_data.find(key);
            if (found == shard.cache_data.end()) {
                Core::errorLogger->LogError("CacheStorage", "LRU eviction target missing from cache_data", {{"func", __func__}});
                shard.lru_pos.erase(key);
                candidate = shard.lru_list.erase(candidate);
                continue;
            }

            auto& item = found->second;
            // 제약: 기록 중인 스냅샷이 있으면 완료 콜백이 올 때까지 이 항목을 지우지 않는다.
            if (item.flush.inFlight)
                continue;

            if (shard.dirty_list.contains(key)) {
                if (!QueueFlushLocked(shard, key, item))
                    return;
                item.state = EntryState::Evicting;
                // 제약: dirty에서 빼야 기록이 끝난 뒤 WriteDone이 EVICTING 항목을 지울 수 있다.
                shard.dirty_list.erase(key);
            }
            else {
                shard.cache_data.erase(found);
            }
            shard.lru_pos.erase(key);
            candidate = shard.lru_list.erase(candidate);
        }
    }

    template<typename Key, typename Result, typename KeyHash>
    LoadClaim CacheStorage<Key, Result, KeyHash>::BeginLoad(uint16_t shardIndex, const Key& key) {
        auto& shard = m_shards[shardIndex];
        std::lock_guard<std::mutex> lock(shard.mutex);
        return BeginLoadLocked(shard, key);
    }

    template<typename Key, typename Result, typename KeyHash>
    LoadClaim CacheStorage<Key, Result, KeyHash>::BeginLoadLocked(Shard& shard, const Key& key) {
        const auto [it, inserted] = shard.cache_data.try_emplace(key);
        if (inserted)
            return LoadClaim::Claimed;
        return it->second.state == EntryState::Reading ? LoadClaim::Reading : LoadClaim::Present;
    }

    template<typename Key, typename Result, typename KeyHash>
    void CacheStorage<Key, Result, KeyHash>::ApplyLoadResultLocked(Shard& shard, const Key& key, const Value* loaded) {
        if (loaded) {
            InsertLocked(shard, key, *loaded, false);
            return;
        }

        auto it = shard.cache_data.find(key);
        if (it != shard.cache_data.end() && it->second.state == EntryState::Reading)
            shard.cache_data.erase(it);
    }

    template<typename Key, typename Result, typename KeyHash>
    void CacheStorage<Key, Result, KeyHash>::MarkDirtyLocked(Shard& shard, const Key& key, Result& result) {
        result.lastModified = clock.GetTimeMS();
        shard.dirty_list.insert(key);
    }

    template<typename Key, typename Result, typename KeyHash>
    template<typename Submit>
    bool CacheStorage<Key, Result, KeyHash>::SubmitFlushLocked(Shard& shard, const Key& key, Result& result, Submit&& submit) {
        if (result.flush.inFlight)
            return false;
        result.flush.Begin(++shard.nextFlushGeneration);
        if (submit(key, result))
            return true;
        result.flush.Cancel();
        return false;
    }

    template<typename Key, typename Result, typename KeyHash>
    bool CacheStorage<Key, Result, KeyHash>::QueueFlushLocked(Shard& shard, const Key& key, Result& result) {
        if (!m_flushFn)
            return false;
        return SubmitFlushLocked(shard, key, result, [this](const Key& flushKey, Result& flushResult) {
            return m_flushFn(flushKey, flushResult) == FlushEnqueueResult::Queued;
        });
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
                if (SubmitFlushLocked(shard, cacheIt->first, cacheIt->second, fn))
                    it = shard.dirty_list.erase(it);
                else
                    ++it;
            }
        }
    }

    template<typename Key, typename Result, typename KeyHash>
    void CacheStorage<Key, Result, KeyHash>::RestoreEvictingEntryLocked(Shard& shard, const Key& key, Result& result) {
        if (result.state != EntryState::Evicting)
            return;

        result.state = EntryState::Available;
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
        auto& item = it->second;
        if (!item.flush.IsCurrent(generation))
            return;
        item.flush.Fail();
        RestoreEvictingEntryLocked(shard, key, item);

        if (item.flush.rollbackCnt >= FLUSH_ROLLBACK_LIMIT) {
            Core::errorLogger->LogError("CacheStorage", "rollback limit exceeded", {{"func", __func__}, {"detail", ResultToString(it->first, item)}});
            shard.dirty_list.insert(key);
            return;
        }
        if (QueueFlushLocked(shard, key, item))
            shard.dirty_list.erase(key); // 다시 보낸 스냅샷이 지금까지의 변경을 모두 담는다.
        else
            shard.dirty_list.insert(key);
    }

    template<typename Key, typename Result, typename KeyHash>
    void CacheStorage<Key, Result, KeyHash>::WriteDone(uint16_t shardIndex, const Key& key, uint64_t generation, bool retryClaim) {
        auto& shard = m_shards[shardIndex];
        std::lock_guard<std::mutex> lock(shard.mutex);
        auto it = shard.cache_data.find(key);
        if (it == shard.cache_data.end())
            return;

        auto& item = it->second;
        if (!item.flush.IsCurrent(generation))
            return;
        if (retryClaim) {
            item.flush.Fail();
            shard.dirty_list.insert(key);
            RestoreEvictingEntryLocked(shard, key, item);
            return;
        }
        item.flush.Succeed();

        // 제약: EVICTING이면서 dirty에 없을 때만 지운다. 기록 중에 다시 바뀐 항목은 남긴다.
        if (item.state == EntryState::Evicting && !shard.dirty_list.contains(key))
            shard.cache_data.erase(it);
    }
}
