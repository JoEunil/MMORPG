#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>
#include <cstddef>
#include <cstdint>

import <chrono>;
import <filesystem>;
import <fstream>;
import <memory>;
import <string>;
import <utility>;
import <vector>;
import Core.Interface.ILogger;
import Core.Interface.LogRecord;
import Core.LoggerGlobal;
import External.Logger;
import External.Logger.JsonFormatter;

TEST(JsonUtilityTest, PreservesStructuredFieldsAndValueTypes) {
    const Core::LogField fields[]{
        {"enabled", true},
        {"signed", int64_t{-7}},
        {"unsigned", uint64_t{18446744073709551615ull}},
        {"duration", 1.25},
        {"label", "quoted \"value\""},
        {"payload", std::vector{std::byte{0}, std::byte{255}}}
    };
    const External::JsonUtility formatter;
    const auto line = formatter.Format({
        .level = Core::LogLevel::Info,
        .event = "CharacterLoaded",
        .message = "first line\nsecond line",
        .fields = fields
    });
    const auto json = nlohmann::json::parse(line);
    EXPECT_EQ(json.at("event"), "CharacterLoaded");
    EXPECT_EQ(json.at("msg"), "first line\nsecond line");
    EXPECT_TRUE(json.at("timestamp").is_number_integer());
    EXPECT_TRUE(json.at("thread_id").is_number_unsigned());

    const auto& data = json.at("data");
    EXPECT_EQ(data.at("enabled"), true);
    EXPECT_EQ(data.at("signed"), -7);
    EXPECT_EQ(data.at("unsigned"), 18446744073709551615ull);
    EXPECT_TRUE(data.at("unsigned").is_number_unsigned());
    EXPECT_EQ(data.at("duration"), 1.25);
    EXPECT_TRUE(data.at("duration").is_number_float());
    EXPECT_EQ(data.at("label"), "quoted \"value\"");
    EXPECT_EQ(data.at("payload"), nlohmann::json::array({0, 255}));
}

class LoggerTest : public ::testing::Test {
    std::unique_ptr<Core::ILogger> m_previousLogger;
    const std::string m_logName = "logger_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());

protected:
    const std::filesystem::path logPath = std::filesystem::path("logs") / (m_logName + ".log");

    void SetUp() override {
        m_previousLogger = std::move(Core::sysLogger);
        Core::sysLogger = std::make_unique<External::Logger>(std::make_shared<External::JsonUtility>());
        External::Logger::Initialize();
        Core::sysLogger->CreateSink(m_logName);
    }

    void CloseLog() {
        Core::sysLogger.reset();
        spdlog::shutdown();
    }

    void TearDown() override {
        if (Core::sysLogger)
            CloseLog();
        Core::sysLogger = std::move(m_previousLogger);
        std::error_code error;
        std::filesystem::remove(logPath, error);
    }
};

TEST_F(LoggerTest, WritesStructuredMessageAndFunctionName) {
    Core::sysLogger->LogInfo("MainServer", "server stop", {{"func", __func__}});
    CloseLog();

    std::ifstream file(logPath);
    ASSERT_TRUE(file.is_open());
    const auto record = nlohmann::json::parse(file);
    EXPECT_EQ(record.at("event"), "MainServer");
    EXPECT_EQ(record.at("msg"), "server stop");
    EXPECT_EQ(record.at("data").at("func"), __func__);
}
