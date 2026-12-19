#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
import <functional>;
import <memory>;
import <vector>;

import Cache.Storage;
import Cache.DB.Connection;
import Cache.DB.IWorker;
import Core.Interface.ICachedClock;

namespace {
    struct Key {
        uint64_t id;
        bool operator==(const Key&) const = default;
        bool operator<(const Key& other) const { return id < other.id; }
    };
    struct KeyHash {
        std::size_t operator()(const Key& key) const { return std::hash<uint64_t>()(key.id); }
    };
    using Item = Cache::CacheItem<int>;
    using Base = Cache::CacheStorage<Key, Item, KeyHash>;

    class FixedClock final : public Core::ICachedClock {
    public:
        uint64_t GetTimeMS() const override { return 0; }
    };

    class RejectingWorker final : public Cache::IDBWorker<Cache::DBConnectionGame> {
    public:
        Cache::DBEnqueueResult Enqueue(Work, std::function<void(FailureReason)>) override { return Cache::DBEnqueueResult::Rejected; }
    };

    class TestStorage final : public Base {
    public:
        TestStorage(Cache::IDBWorker<Cache::DBConnectionGame>& worker, Core::ICachedClock& clock, size_t maxEntries)
            : Base(worker, clock, maxEntries) {}
        using Base::Lock;
        using Base::BeginLoad;
        using Base::TryGet;
        using Base::ShardView;
    };

    class CacheStorageTest : public ::testing::Test {
    protected:
        RejectingWorker worker;
        FixedClock clock;
        std::unique_ptr<TestStorage> storage;
        std::vector<uint64_t> generations;
        bool acceptFlush = true;

        void Make(size_t maxEntries) {
            storage = std::make_unique<TestStorage>(worker, clock, maxEntries);
            storage->SetFlushFn([this](const Key&, Item& item) {
                if (!acceptFlush) return Cache::FlushEnqueueResult::Failed;
                generations.push_back(item.flush.generation);
                return Cache::FlushEnqueueResult::Queued;
            });
        }
        const auto& Shard() { return storage->ShardView(0); }
        const Item* Find(uint64_t id) {
            const auto found = Shard().cache_data.find(Key{id});
            return found == Shard().cache_data.end() ? nullptr : &found->second;
        }
        Cache::EntryState State(uint64_t id) { return Find(id)->state; }
        bool IsDirty(uint64_t id) { return Shard().dirty_list.contains(Key{id}); }

        void Load(uint64_t id) {
            auto entry = storage->Lock(0, Key{id});
            ASSERT_EQ(entry.BeginLoad(), Cache::LoadClaim::Claimed);
            const int loaded = 0;
            entry.ApplyLoadResult(&loaded);
        }
        void Modify(uint64_t id) { storage->Lock(0, Key{id}).MarkDirty(); }
        void LoadDirty(uint64_t id) {
            Load(id);
            Modify(id);
        }
    };
}

TEST_F(CacheStorageTest, EvictsCleanEntriesAndSkipsInFlightOnes) {
    Make(2);
    LoadDirty(1);
    storage->ForEachDirty([](const Key&, Item&) { return true; });
    Load(2);
    Load(3);

    EXPECT_TRUE(Find(1)); // 기록 중이라 건너뛴다.
    EXPECT_FALSE(Find(2));
    EXPECT_EQ(Shard().lru_list.size(), 2u);
}

TEST_F(CacheStorageTest, DirtyEntryWaitsAsEvictingAndNewEntryIsKeptWhenFlushIsRejected) {
    Make(1);
    LoadDirty(1);
    acceptFlush = false;
    Load(2);
    EXPECT_EQ(State(1), Cache::EntryState::Available);
    EXPECT_TRUE(Find(2));

    acceptFlush = true;
    Load(3);
    EXPECT_EQ(State(1), Cache::EntryState::Evicting);
    EXPECT_FALSE(IsDirty(1));

    storage->WriteDone(0, Key{1}, generations.back());
    EXPECT_FALSE(Find(1));
}

TEST_F(CacheStorageTest, RollbackIgnoresStaleGenerationAndStopsAtLimit) {
    Make(4);
    LoadDirty(1);
    storage->ForEachDirty([this](const Key&, Item& item) { generations.push_back(item.flush.generation); return true; });
    const auto first = generations.back();
    storage->Rollback(0, Key{1}, first);
    storage->WriteDone(0, Key{1}, first);
    EXPECT_TRUE(Find(1)->flush.inFlight);

    storage->Rollback(0, Key{1}, generations.back());
    storage->Rollback(0, Key{1}, generations.back());
    EXPECT_EQ(Find(1)->flush.rollbackCnt, Cache::FLUSH_ROLLBACK_LIMIT);
    EXPECT_FALSE(Find(1)->flush.inFlight);
    EXPECT_TRUE(IsDirty(1));
}

TEST_F(CacheStorageTest, EntryRevivedDuringEvictionWriteIsKept) {
    Make(1);
    LoadDirty(1);
    Load(2);
    {
        auto entry = storage->Lock(0, Key{1});
        entry.RestoreEvicting();
        entry.MarkDirty();
    }

    storage->WriteDone(0, Key{1}, generations.back());

    EXPECT_EQ(State(1), Cache::EntryState::Available);
    EXPECT_TRUE(IsDirty(1));
}

TEST_F(CacheStorageTest, LoadClaimIsExclusiveAndFailureReleasesIt) {
    Make(4);
    EXPECT_EQ(storage->BeginLoad(0, Key{1}), Cache::LoadClaim::Claimed);
    EXPECT_EQ(storage->BeginLoad(0, Key{1}), Cache::LoadClaim::Reading);
    EXPECT_EQ(storage->TryGet(0, Key{1}).status, Cache::CACHE_STATUS::DB_READING);

    storage->Lock(0, Key{1}).ApplyLoadResult(nullptr);

    EXPECT_EQ(storage->BeginLoad(0, Key{1}), Cache::LoadClaim::Claimed);
}
