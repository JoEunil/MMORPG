#include <gtest/gtest.h>

#include <mysqlconn/include/mysql/jdbc.h>

#include <cstdint>
import <atomic>;
import <format>;
import <latch>;
import <memory>;
import <string>;
import <thread>;
import <vector>;

import Cache.DB.Config;
import Cache.DB.Connection;
import Cache.DB.StatementId;
import Cache.TestSupport;

// GAME_TEST_DATABASE=1일 때만 실행한다. init.sql과 procedure.sql을 적용한 테스트 DB가 필요하다.

namespace {
    constexpr int BUYER_COUNT = 40; 
    constexpr uint64_t SELLER_ID = 9'000'000'000'000; // 시딩한 캐릭터와 겹치지 않는 ID
    constexpr uint64_t FIRST_BUYER_ID = SELLER_ID + 1;

    class BazaarPurchaseTest : public ::testing::Test {
    protected:
        void SetUp() override {
            if (Cache::GetEnvVar("GAME_TEST_DATABASE") != "1")
                GTEST_SKIP() << "Requires a test DB; opt in with GAME_TEST_DATABASE=1";
            admin.reset(sql::mysql::get_driver_instance()->connect(
                Cache::DB_HOST_BAZAAR, Cache::DB_USER_BAZAAR, Cache::DB_PASS_BAZAAR));
            admin->setSchema(Cache::DB_DB_BAZAAR);
            DeleteTestRows();
        }

        void TearDown() override {
            if (admin)
                DeleteTestRows();
        }

        void Execute(const std::string& query) {
            std::unique_ptr<sql::Statement> statement(admin->createStatement());
            statement->execute(query);
        }

        uint64_t InsertListing() {
            Execute(std::format("INSERT INTO bazaar (item_id, seller_id, item_type, price, listed_at) VALUES (1, {}, 1, 50, NOW())", SELLER_ID));
            std::unique_ptr<sql::Statement> statement(admin->createStatement());
            std::unique_ptr<sql::ResultSet> result(statement->executeQuery("SELECT LAST_INSERT_ID()"));
            result->next();
            return result->getUInt64(1);
        }

        std::unique_ptr<sql::Connection> admin;

    private:
        void DeleteTestRows() {
            Execute(std::format("DELETE FROM buyer_outbox WHERE char_id >= {}", SELLER_ID));
            Execute(std::format("DELETE FROM bazaar_claim WHERE seller_id = {}", SELLER_ID));
            Execute(std::format("DELETE FROM bazaar_log WHERE seller_id = {}", SELLER_ID));
            Execute(std::format("DELETE FROM bazaar WHERE seller_id = {}", SELLER_ID));
            Execute(std::format("DELETE FROM characters_diamond WHERE char_id >= {}", SELLER_ID));
        }
    };
}

TEST_F(BazaarPurchaseTest, SellsListingToOnlyOneOfConcurrentBuyers) {
    const uint64_t listingID = InsertListing();
    std::vector<Cache::DBConnectionBazaar> connections(BUYER_COUNT);
    for (int i = 0; i < BUYER_COUNT; ++i) {
        Execute(std::format("INSERT INTO characters_diamond (char_id, diamond) VALUES ({}, 1000)", FIRST_BUYER_ID + i));
        connections[i].Initialize();
    }

    std::latch start(BUYER_COUNT);
    std::atomic<int> successCount = 0;
    std::atomic<int> soldOutCount = 0;
    {
        std::vector<std::jthread> buyers;
        for (int i = 0; i < BUYER_COUNT; ++i) {
            buyers.emplace_back([&, i] {
                start.arrive_and_wait();
                const auto result = connections[i].ExecuteSelect(Cache::StatementId::BuyBazaarListing, listingID, FIRST_BUYER_ID + i);
                if (!result || !result->next())
                    return;
                const auto status = result->getInt64("result");
                if (status == 1)
                    ++successCount;
                else if (status == 0)
                    ++soldOutCount;
            });
        }
    }

    EXPECT_EQ(successCount, 1);
    EXPECT_EQ(soldOutCount, BUYER_COUNT - 1);
}
