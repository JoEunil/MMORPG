#include <cstdint>
#include <gtest/gtest.h>

import Net.Session.FloodDetect;
import Net.Config;

namespace {
	constexpr uint64_t START_MS = 1000;
	constexpr uint64_t RECVS_PER_BUCKET = Net::RECV_TOKEN_CAPACITY / Net::RECV_UNIT;
}

TEST(FloodDetectTest, RecvFloodWithinSameTime) {
	Net::TrafficFloodDetector detector;
	for (uint64_t i = 0; i < RECVS_PER_BUCKET; i++)
		EXPECT_FALSE(detector.ByteReceived(10, START_MS));
	EXPECT_TRUE(detector.ByteReceived(10, START_MS));
}

TEST(FloodDetectTest, RecvTokensRefillOverTime) {
	Net::TrafficFloodDetector detector;
	for (uint64_t i = 0; i < RECVS_PER_BUCKET; i++)
		detector.ByteReceived(10, START_MS);
	const uint64_t oneRecvLater = START_MS + Net::RECV_UNIT / Net::RECV_TOKEN_REFILL_RATE;
	EXPECT_FALSE(detector.ByteReceived(10, oneRecvLater));
}

TEST(FloodDetectTest, BytesFloodWithinSameTime) {
	Net::TrafficFloodDetector detector;
	EXPECT_FALSE(detector.ByteReceived(Net::BYTES_TOKEN_CAPACITY, START_MS));
	EXPECT_TRUE(detector.ByteReceived(1, START_MS));
}

TEST(FloodDetectTest, BytesTokensRefillOverTime) {
	Net::TrafficFloodDetector detector;
	detector.ByteReceived(Net::BYTES_TOKEN_CAPACITY, START_MS);
	EXPECT_FALSE(detector.ByteReceived(Net::BYTES_TOKEN_REFILL_RATE, START_MS + 1));
}
