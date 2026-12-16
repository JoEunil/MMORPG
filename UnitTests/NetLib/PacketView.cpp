#include <cstddef>
#include <cstdint>
#include <cstring>
#include <gtest/gtest.h>

import <vector>;
import Net.ClientContext.PacketView;
import Net.Config;

TEST(PacketViewTest, ReleaseReturnsToOwnerOnce) {
	class Releaser : public Net::IBufferRelease {
	public:
		Net::PacketView* returned = nullptr;
		int count = 0;
		void ReleaseBuffer(Net::PacketView* packet) override {
			returned = packet;
			++count;
			packet->Clear();
		}
	} releaser;
	Net::PacketView packet;
	packet.SetOwner(&releaser);
	packet.Release();
	EXPECT_EQ(releaser.returned, &packet);
	EXPECT_EQ(releaser.count, 1);
	packet.Release();
	EXPECT_EQ(releaser.count, 1);
}

TEST(PacketViewTest, PointsIntoContiguousRange) {
	std::vector<std::byte> buffer(30);
	Net::PacketView packet;
	packet.SetBufferInfo(Net::PacketBufferInfo{ 3, 11, 15 }, buffer.data());
	packet.SetSessionId(111);

	EXPECT_EQ(packet.GetLength(), 5);
	EXPECT_EQ(packet.GetPtr(), &buffer[11]);
	EXPECT_EQ(packet.GetSessionID(), 111);
}

TEST(PacketViewTest, JoinsRangeThatWrapsAround) {
	std::vector<std::byte> data(Net::RING_BUFFER_SIZE, std::byte{'0'});
	const uint16_t front = Net::RING_BUFFER_SIZE - 3;
	const uint16_t rear = 1;
	data[front] = std::byte{'1'};
	data[front + 1] = std::byte{'2'};
	data[front + 2] = std::byte{'3'};
	data[0] = std::byte{'4'};
	data[1] = std::byte{'5'};

	Net::PacketView packet;
	packet.SetBufferInfo(Net::PacketBufferInfo{ 3, front, rear }, data.data());

	ASSERT_EQ(packet.GetLength(), 5);
	EXPECT_EQ(std::memcmp(packet.GetPtr(), "12345", 5), 0);
}
