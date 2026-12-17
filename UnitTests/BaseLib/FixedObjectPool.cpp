#include <gtest/gtest.h>
import <set>;
import <thread>;
import <mutex>;
import <stdexcept>;

import Base.FixedObjectPool;

namespace {
    struct Dummy { int v = 0; };
}

TEST(FixedObjectPoolTest, ConstructorFailureDestroysCompletedObjects) {
    struct ThrowingObject {
        int* destructions;
        ThrowingObject(int* attempts, int* destroyed) : destructions(destroyed) {
            if (++*attempts == 3)
                throw std::runtime_error("construction failed");
        }
        ~ThrowingObject() { ++*destructions; }
    };

    int attempts = 0;
    int destructions = 0;
    using Pool = Base::FixedObjectPool<ThrowingObject, 4>;
    EXPECT_THROW({ Pool pool(&attempts, &destructions); }, std::runtime_error);
    EXPECT_EQ(attempts, 3);
    EXPECT_EQ(destructions, 2);
}

TEST(FixedObjectPoolTest, ExhaustionReturnsNullptr) {
    Base::FixedObjectPool<Dummy, 4> pool;
    for (int i = 0; i < 4; ++i)
        EXPECT_NE(pool.Allocate(), nullptr) << "i=" << i;   // 4개까진 성공
    EXPECT_EQ(pool.Allocate(), nullptr);   // 5번째는 고갈 → nullptr
}

TEST(FixedObjectPoolTest, DeallocateReusesSameSlot) {
    Base::FixedObjectPool<Dummy, 2> pool;
    Dummy* a = pool.Allocate();
    pool.Allocate();
    EXPECT_EQ(pool.Allocate(), nullptr);
    pool.Deallocate(a);
    EXPECT_EQ(pool.Allocate(), a);  // 반납한 슬롯을 다시 준다
}

TEST(FixedObjectPoolTest, MultiThreadSafe) {
    constexpr size_t SIZE = 50000;
    constexpr int THREADS = 5;
    constexpr int REQUEST = 10000;
    Base::FixedObjectPool<Dummy, SIZE> pool;

    std::vector<std::thread> threads;
    std::atomic<int> nullCount = 0;
    std::atomic<int> successCount = 0;

    std::set<Dummy*> allocated;
    std::mutex setMutex;

    for (int i = 0; i < THREADS; i++)
    {
        threads.push_back(std::thread([&]() {
            std::set<Dummy*> local;
            for (int j = 0; j < REQUEST; j++)
            {
                Dummy* d = pool.Allocate();
                if (d !=  nullptr) {
                    local.insert(d);
                    successCount.fetch_add(1, std::memory_order_relaxed);
                }
                else {
                    nullCount.fetch_add(1, std::memory_order_relaxed);
                }
            }
            std::lock_guard<std::mutex> lock(setMutex);
            allocated.insert(local.begin(), local.end());
            }));
    }

    for (int i = 0; i < THREADS; i++) {
        threads[i].join();
    }
    EXPECT_EQ(allocated.size(), THREADS * REQUEST);

    for (Dummy* d: allocated)
    {
        pool.Deallocate(d);
    }

    EXPECT_EQ(nullCount, 0);
    EXPECT_EQ(successCount, THREADS * REQUEST);
}
