#include <cstddef>
#include <cstdint>
#include <cstring>
#include <gtest/gtest.h>

import <memory>;
import <optional>;
import <vector>;

import Net.PacketFilter;
import Net.ClientContext.AccumulatedBuffer;
import Net.ClientContext.Jitter;
import Net.PerfCollector.IJitterCounter;
import Net.Config;
import Core.Packet.Types;
import Core.Interface.IPacketDispatcher;
import Core.Interface.IPacketView;
import Core.Interface.ICachedClock;

namespace {
	constexpr uint64_t SESSION = 7;
	constexpr uint8_t HEALTHY = Net::MASK_EXIST | Net::MASK_AUTHENTICATED | Net::MASK_NOT_CHEAT;

	Core::PacketStruct<Core::EnterWorldRequestBody> EnterWorldPacket() {
		Core::PacketStruct<Core::EnterWorldRequestBody> packet{};
		packet.header.magic = Core::MAGIC;
		packet.header.opcode = Core::OP::ENTER_WORLD;
		packet.header.flags = 0;
		packet.header.length = sizeof(packet);
		packet.body.characterID = 12345;
		return packet;
	}

	class FakeDispatcher : public Core::IPacketDispatcher {
	public:
		uint8_t health = HEALTHY;
		int processed = 0;
		void Process(std::unique_ptr<Core::IPacketView, Core::PacketViewDeleter>) override { ++processed; }
		void Disconnect(uint64_t) override {}
		uint8_t HealthCheck(uint64_t) override { return health; }
	};

	class FakeJitterCounter : public Net::IJitterCounter {
	public:
		void AddJitterCnt() override {}
	};

	class FakeClock : public Core::ICachedClock {
	public:
		uint64_t GetTimeMS() const override { return 1000; }
	};

	class FakePacketView : public Core::IPacketView {
	public:
		std::vector<std::byte> bytes;
		uint8_t opcode;
		FakePacketView(uint8_t op, size_t length) : bytes(length), opcode(op) {}
		uint64_t GetSessionID() const override { return SESSION; }
		std::byte* GetPtr() const override { return const_cast<std::byte*>(bytes.data()); }
		uint16_t GetLength() const override { return static_cast<uint16_t>(bytes.size()); }
		uint8_t GetOpcode() const override { return opcode; }
		void Release() override {}
	};
}

class HasCompletePacketTest : public ::testing::Test {
protected:
	std::vector<std::byte> ring = std::vector<std::byte>(Net::RING_BUFFER_SIZE);
	Net::AccumulatedBuffer received{ ring.data() };
	Net::PacketHeader header{};

	// 링 버퍼의 start 위치부터 len바이트를 받은 상태로 만든다. 끝을 넘으면 앞으로 이어 쓴다.
	void Receive(uint16_t start, const void* data, size_t len) {
		if (start != 0) {
			received.Push(start);
			received.Pop(start);
		}
		const auto* source = static_cast<const std::byte*>(data);
		for (size_t i = 0; i < len; i++)
			ring[(start + i) & Net::RING_BUFFER_SIZE_MASK] = source[i];
		received.Push(static_cast<uint32_t>(len));
	}

	Net::PacketValidation Check() {
		return Net::NetPacketFilter::HasCompletePacket(received, header, SESSION);
	}
};

TEST_F(HasCompletePacketTest, WaitsForWholePacket) {
	const auto packet = EnterWorldPacket();
	Receive(0, &packet, sizeof(packet) - 1);
	EXPECT_EQ(Check(), Net::PacketValidation::Incomplete);
}

TEST_F(HasCompletePacketTest, CompletePacket) {
	const auto packet = EnterWorldPacket();
	Receive(0, &packet, sizeof(packet));
	EXPECT_EQ(Check(), Net::PacketValidation::Complete);
	EXPECT_EQ(header.opcode, Core::OP::ENTER_WORLD);
}

TEST_F(HasCompletePacketTest, HeaderSplitAcrossBufferEnd) {
	const auto packet = EnterWorldPacket();
	Receive(Net::RING_BUFFER_SIZE - 3, &packet, sizeof(packet));
	EXPECT_EQ(Check(), Net::PacketValidation::Complete);
	EXPECT_EQ(header.opcode, Core::OP::ENTER_WORLD);
}

TEST_F(HasCompletePacketTest, RejectsInvalidHeader) {
	auto packet = EnterWorldPacket();
	packet.header.magic = static_cast<uint16_t>(Core::MAGIC + 1);
	Receive(0, &packet, sizeof(packet));
	EXPECT_EQ(Check(), Net::PacketValidation::Invalid);
}

class TryDispatchTest : public ::testing::Test {
protected:
	FakeDispatcher dispatcher;
	FakeJitterCounter jitterCounter;
	FakeClock clock;
	Net::NetPacketFilter filter{ dispatcher, jitterCounter, clock };
	Net::Jitter jitter;
	std::optional<uint64_t> pongRTT;

	bool Dispatch(uint8_t opcode) {
		FakePacketView packet(opcode, sizeof(Core::PacketStruct<Core::Pong>));
		return filter.TryDispatch(std::unique_ptr<Core::IPacketView, Core::PacketViewDeleter>(&packet), jitter, pongRTT);
	}
};

TEST_F(TryDispatchTest, OnlyAuthPassesBeforeSessionExists) {
	dispatcher.health = 0;
	EXPECT_FALSE(Dispatch(Core::OP::ENTER_WORLD));
	EXPECT_TRUE(Dispatch(Net::AUTH_OPCODE));
	EXPECT_EQ(dispatcher.processed, 1);
}

TEST_F(TryDispatchTest, RejectsUnauthenticatedSession) {
	dispatcher.health = Net::MASK_EXIST | Net::MASK_NOT_CHEAT;
	EXPECT_FALSE(Dispatch(Core::OP::ENTER_WORLD));
	EXPECT_EQ(dispatcher.processed, 0);
}

TEST_F(TryDispatchTest, DispatchesRequestOfHealthySession) {
	EXPECT_TRUE(Dispatch(Core::OP::ENTER_WORLD));
	EXPECT_EQ(dispatcher.processed, 1);
}

TEST_F(TryDispatchTest, PongStaysInNetAndReportsRtt) {
	EXPECT_TRUE(Dispatch(Net::PONG_OPCODE));
	EXPECT_TRUE(pongRTT.has_value());
	EXPECT_EQ(dispatcher.processed, 0);
}
