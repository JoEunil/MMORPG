#include <cstdint>
#include <gtest/gtest.h>

import <array>;
import <memory>;
import <utility>;

import Net.PacketPool;
import Net.Config;
import Core.Interface.IPacketPoolManager;

namespace {
	constexpr std::array<std::pair<Core::PacketPoolType, uint32_t>, 3> POOLS{{
		{Core::PacketPoolType::Normal, Net::NORMAL_PACKET_LENGTH},
		{Core::PacketPoolType::Big, Net::BIG_PACKET_LENGTH},
		{Core::PacketPoolType::Giant, Net::GIANT_PACKET_LENGTH}
	}};
}

class PacketPoolManagerTest : public ::testing::Test {
protected:
	std::unique_ptr<Net::PacketPoolManager> manager = std::make_unique<Net::PacketPoolManager>();
};

TEST_F(PacketPoolManagerTest, UniquePacketReturnsToItsPool) {
	for (const auto& [type, capacity] : POOLS) {
		const size_t before = manager->GetPoolSize(type);
		{
			auto packet = manager->AcquireUnique(type);
			ASSERT_NE(packet, nullptr);
			EXPECT_EQ(packet->GetCapacity(), capacity);
			EXPECT_EQ(packet->GetLength(), 0);
			EXPECT_EQ(manager->GetPoolSize(type), before - 1);
		}
		EXPECT_EQ(manager->GetPoolSize(type), before);
	}
}

TEST_F(PacketPoolManagerTest, SharedPacketReturnsAfterLastOwner) {
	for (const auto& [type, capacity] : POOLS) {
		const size_t before = manager->GetPoolSize(type);
		auto packet = manager->Acquire(type);
		ASSERT_NE(packet, nullptr);
		EXPECT_EQ(packet->GetCapacity(), capacity);
		auto copy = packet;
		packet.reset();
		EXPECT_EQ(manager->GetPoolSize(type), before - 1);
		copy.reset();
		EXPECT_EQ(manager->GetPoolSize(type), before);
	}
}
