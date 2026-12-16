#include <cstddef>
#include <gtest/gtest.h>

import <memory>;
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
	class FakeDispatcher : public Core::IPacketDispatcher {
	public:
		void Process(std::unique_ptr<Core::IPacketView, Core::PacketViewDeleter>) override {}
		void Disconnect(uint64_t) override {}
		uint8_t HealthCheck(uint64_t) override { return 0; }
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
		Core::PacketStruct<Core::EnterWorldRequestBody> packet;
		packet.header.opcode = Core::OP::ENTER_WORLD;
		packet.header.flags = 0;
		packet.header.magic = Core::MAGIC;
		packet.header.length = sizeof(Core::PacketStruct<Core::EnterWorldRequestBody>);
		packet.body.characterID = 12345;
		return packet;
	}
}

class ClientContextTest : public ::testing::Test {
public:
	FakeDispatcher dispatcher;
	FakeJitterCounter jitterCounter;
	FakeClock clock;
	FakePongReceiver pongReceiver;
	Net::NetPacketFilter filter{ dispatcher, jitterCounter, clock };
	Net::PacketViewPool packetViews;
	Net::ClientContext context{ filter, packetViews, SharedOverlappedPool(), pongReceiver };
	ClientContextTest() {
		context.InitSession(12345);
	}
	std::byte* GetRecvBuffer() {
		return context.BeginRecvIO(12345).data();
	}
};

TEST_F(ClientContextTest, recvFragment) {
	auto p = GetTestPacket();
	std::byte* buf = GetRecvBuffer();
	std::memcpy(buf, &p, sizeof(p)-3);
	EXPECT_TRUE(context.EnqueueRecvQ(12345, buf, sizeof(p) - 3));
	context.CompleteRecvIO(12345);
}

TEST_F(ClientContextTest, protectInvalidEnqueue) {
	auto p = GetTestPacket();
	std::byte* buf = GetRecvBuffer();
	std::memcpy(buf, &p, sizeof(p) - 3);
	EXPECT_FALSE(context.EnqueueRecvQ(1, buf, sizeof(p) - 3)); // invalid session
	EXPECT_FALSE(context.EnqueueRecvQ(12345, buf, Net::RECV_BUFFER_SIZE + 1)); // invalid recv length
	EXPECT_FALSE(context.EnqueueRecvQ(12345, buf + 1, sizeof(p) - 3)); // invalid start pointer
	context.CompleteRecvIO(12345);
}
