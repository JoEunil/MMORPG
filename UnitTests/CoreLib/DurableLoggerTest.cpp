#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <gtest/gtest.h>

import Base.WAL;
import Core.Cache.DurableLogger;
import Core.Interface.IDurableLog;

TEST(DurableLoggerTest, ReplaysRecordsAfterImmediateShutdown) {
    constexpr auto prefix = "durableLoggerShutdownTest";
    constexpr auto segment = "durableLoggerShutdownTest.1";
    constexpr auto type = Core::DurableLogType::CacheMessage;
    constexpr std::array payload{std::byte{1}, std::byte{2}, std::byte{3}};
    std::filesystem::remove(segment);

    {
        Core::DurableLogger logger;
        ASSERT_TRUE(logger.Initialize(prefix));
        ASSERT_TRUE(logger.Write(type, payload.data(), payload.size()));
    }

    int records = 0;
    {
        Base::WAL wal(prefix, 1000, [&](const Base::WALHeader& header, const std::byte* data) {
            ++records;
            EXPECT_EQ(header.type, static_cast<uint16_t>(type));
            ASSERT_EQ(header.length, payload.size());
            EXPECT_TRUE(std::equal(payload.begin(), payload.end(), data));
        });
        EXPECT_FALSE(wal.ReplayDegraded());
    }
    EXPECT_EQ(records, 1);
    std::filesystem::remove(segment);
}
