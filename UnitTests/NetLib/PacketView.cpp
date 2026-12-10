#include <cstddef>
#include <gtest/gtest.h>

#include <cstdint>

import Core.Interface.IPacketView;
import Net.ClientContext.PacketView;
import Net.Config;

import Net.IOCP.Overlapped.Pool;

TEST(PacketViewReleaseTest, ReturnsToInjectedReleaserAndClearsOwner) {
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

class PacketViewTest : public ::testing::Test {
protected:
	PacketViewTest() {
		for (int i = 0; i < 10; ++i) {
			packetViewPool.push_back(new Net::PacketView());
		}
	}
	~PacketViewTest() {
		for (auto pv : packetViewPool) {
			delete pv;
		}
	}
	std::vector<Net::PacketView*> packetViewPool;

	Net::PacketView* Getter() {
		if (packetViewPool.empty()) {
			return new Net::PacketView();
		}
		Net::PacketView* res = packetViewPool.back();
		packetViewPool.pop_back();
		return res;
	}
};

TEST_F(PacketViewTest, InitStatus) {
	Net::PacketView* pv = Getter();
	EXPECT_EQ(pv->GetPtr(), nullptr);
}

TEST_F(PacketViewTest, SetterGetter) {
	Net::PacketView* pv = Getter();
	Net::PacketBufferInfo info{ 3, 11, 15};
	std::vector<std::byte> buffer(30);
	pv->SetBufferInfo(info, &buffer[0]);
	Net::PacketBufferInfo retrievedInfo = pv->GetBufferInfo();
	EXPECT_EQ(retrievedInfo.seq, 3);
	EXPECT_EQ(retrievedInfo.front,11);
	EXPECT_EQ(retrievedInfo.rear, 15);
	EXPECT_EQ(pv->GetLength(), 5);

	pv->SetSessionId(111);
	EXPECT_EQ(111, pv->GetSessionID());
	EXPECT_EQ(&buffer[11], pv->GetPtr());
}

TEST_F(PacketViewTest, JoinBuffer) {
	std::vector<std::byte> data(Net::RING_BUFFER_SIZE, std::byte{'0'});
	uint16_t front = Net::RING_BUFFER_SIZE - 3;
	uint16_t rear = 1;
	data[front] = std::byte{'1'};
	data[front+1] = std::byte{'2'};
	data[front + 2] = std::byte{'3'};
	data[0] = std::byte{'4'};
	data[1] = std::byte{'5'};
	Net::PacketView* pv = Getter();
	Net::PacketBufferInfo info{ 3, front, rear };
	pv->SetBufferInfo(info, reinterpret_cast<std::byte*>(& data[0]));
	std::byte* ptr = pv->GetPtr();
	uint16_t len = pv->GetLength();

	ASSERT_EQ(len, 5);
	EXPECT_TRUE(strncmp(reinterpret_cast<char*>(ptr), "12345", len) == 0);
}

