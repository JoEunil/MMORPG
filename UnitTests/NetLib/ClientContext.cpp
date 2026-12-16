#include <cstddef>
#include <cstdint>
#include <cstring>
#include <gtest/gtest.h>

import <memory>;
import <vector>;
import Net.ClientContext;
import Net.PacketFilter;
import Net.PerfCollector.IJitterCounter;
import Net.Session.IPongReceiver;
import Net.IOCP.Overlapped.Pool;
import Net.Config;
import Core.Packet.Types;
import Core.Interface.IPacketDispatcher;
import Core.Interface.IPacketView;
import Core.Interface.ICachedClock;

namespace {
	constexpr uint64_t SESSION = 12345;

	using PacketViewPtr = std::unique_ptr<Core::IPacketView, Core::PacketViewDeleter>;

	// 받은 PacketView를 들고 있다가 테스트가 원할 때 반납한다.
	class FakeDispatcher : public Core::IPacketDispatcher {
	public:
		std::vector<PacketViewPtr> packets;
		int disconnects = 0;
		void Process(PacketViewPtr packet) override { packets.push_back(std::move(packet)); }
		void Disconnect(uint64_t) override { ++disconnects; }
		uint8_t HealthCheck(uint64_t) override { return Net::MASK_EXIST | Net::MASK_AUTHENTICATED | Net::MASK_NOT_CHEAT; }
	};
	class FakeJitterCounter : public Net::IJitterCounter {
	public:
		void AddJitterCnt() override {}
	};
	class FakeClock : public Core::ICachedClock {
	public:
		uint64_t GetTimeMS() const override { return 0; }
	};
	class FakePongReceiver : public Net::IPongReceiver {
	public:
		void PongReceived(uint64_t, uint64_t) override {}
	};

	// overlapped 8만 개를 미리 만드는 풀이라 테스트마다 새로 만들지 않고 공유한다.
	Net::OverlappedExPool& SharedOverlappedPool() {
		static Net::OverlappedExPool pool;
		return pool;
	}

	Core::PacketStruct<Core::EnterWorldRequestBody> GetTestPacket() {
		Core::PacketStruct<Core::EnterWorldRequestBody> packet{};
		packet.header.opcode = Core::OP::ENTER_WORLD;
		packet.header.flags = 0;
		packet.header.magic = Core::MAGIC;
		packet.header.length = sizeof(Core::PacketStruct<Core::EnterWorldRequestBody>);
		packet.body.characterID = 12345;
		return packet;
	}
}

class ClientContextTest : public ::testing::Test {
protected:
	FakeDispatcher dispatcher;
	FakeJitterCounter jitterCounter;
	FakeClock clock;
	FakePongReceiver pongReceiver;
	Net::NetPacketFilter filter{ dispatcher, jitterCounter, clock };
	Net::PacketViewPool packetViews;
	Net::ClientContext context{ filter, packetViews, SharedOverlappedPool(), pongReceiver };

	ClientContextTest() {
		context.InitSession(SESSION);
	}

	void TearDown() override {
		dispatcher.packets.clear();
	}

	std::byte* GetRecvBuffer() {
		return context.BeginRecvIO(SESSION).data();
	}

	// recv 하나를 걸고, 완전한 패킷 하나를 받은 상태로 만든다. recv 완료는 호출하지 않는다.
	void ReceiveCompletePacket() {
		const auto packet = GetTestPacket();
		std::byte* buf = GetRecvBuffer();
		ASSERT_NE(buf, nullptr);
		std::memcpy(buf, &packet, sizeof(packet));
		ASSERT_TRUE(context.EnqueueRecvQ(SESSION, buf, sizeof(packet)));
	}
};

TEST_F(ClientContextTest, KeepsPartialPacket) {
	auto p = GetTestPacket();
	std::byte* buf = GetRecvBuffer();
	std::memcpy(buf, &p, sizeof(p) - 3);
	EXPECT_TRUE(context.EnqueueRecvQ(SESSION, buf, sizeof(p) - 3));
	EXPECT_TRUE(dispatcher.packets.empty());
	context.CompleteRecvIO(SESSION);
}

TEST_F(ClientContextTest, RejectsInvalidEnqueue) {
	auto p = GetTestPacket();
	std::byte* buf = GetRecvBuffer();
	std::memcpy(buf, &p, sizeof(p) - 3);
	EXPECT_FALSE(context.EnqueueRecvQ(1, buf, sizeof(p) - 3)); // invalid session
	EXPECT_FALSE(context.EnqueueRecvQ(SESSION, buf, Net::RECV_BUFFER_SIZE + 1)); // invalid recv length
	EXPECT_FALSE(context.EnqueueRecvQ(SESSION, buf + 1, sizeof(p) - 3)); // invalid start pointer
	context.CompleteRecvIO(SESSION);
}

TEST_F(ClientContextTest, DispatchesCompletePacket) {
	ReceiveCompletePacket();
	context.CompleteRecvIO(SESSION);
	ASSERT_EQ(dispatcher.packets.size(), 1u);
	EXPECT_EQ(dispatcher.packets[0]->GetOpcode(), Core::OP::ENTER_WORLD);
	EXPECT_EQ(dispatcher.packets[0]->GetSessionID(), SESSION);
}

TEST_F(ClientContextTest, BeginRecvIORejectsOtherSessionAndDisconnected) {
	EXPECT_TRUE(context.BeginRecvIO(SESSION + 1).empty());
	context.Disconnect();
	EXPECT_TRUE(context.BeginRecvIO(SESSION).empty());
}

TEST_F(ClientContextTest, NotifiesDisconnectOnceAfterLastPacketView) {
	ReceiveCompletePacket();
	context.CompleteRecvIO(SESSION);
	ASSERT_EQ(dispatcher.packets.size(), 1u);

	context.Disconnect();
	EXPECT_EQ(dispatcher.disconnects, 0);

	dispatcher.packets.clear();
	EXPECT_EQ(dispatcher.disconnects, 1);

	context.Disconnect();
	EXPECT_EQ(dispatcher.disconnects, 1);
}

TEST_F(ClientContextTest, RecyclesOnlyAfterRecvAndPacketViewsAreDone) {
	ReceiveCompletePacket();
	context.Disconnect();
	EXPECT_FALSE(context.CanRecycle()); // pending recv, PacketView 모두 남음

	context.CompleteRecvIO(SESSION);
	EXPECT_FALSE(context.CanRecycle()); // PacketView가 남음

	dispatcher.packets.clear();
	EXPECT_TRUE(context.CanRecycle());
}

TEST_F(ClientContextTest, DoesNotRecycleWhileConnected) {
	EXPECT_FALSE(context.CanRecycle());
	context.Disconnect();
	EXPECT_TRUE(context.CanRecycle());
}
