#include <cstddef>
#include <gtest/gtest.h>

#include <NetLibrary/ClientContext.h>
#include <CoreLib/Packet/PacketTypes.h>

namespace {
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
	Net::ClientContext context;
	ClientContextTest() {
		context.InitSession(12345);
	}
	uint16_t GetRecvBuffer(std::byte*& buf) {
		return context.BeginRecvIO(12345, buf);
	}
	int WorkingCount() const {
		return context.m_workingCnt.load();
	}
	void Disconnect() {
		context.m_connected.store(false, std::memory_order_seq_cst);
	}
};

TEST_F(ClientContextTest, recvFragment) {
	auto p = GetTestPacket(); 
	std::byte* buf;
	GetRecvBuffer(buf);
	std::memcpy(buf, &p, sizeof(p)-3);
	EXPECT_TRUE(context.EnqueueRecvQ(12345, buf, sizeof(p) - 3));
	EXPECT_EQ(WorkingCount(), 0);
	context.CompleteRecvIO(12345);
}

TEST_F(ClientContextTest, protectInvalidEnqueue) {
	auto p = GetTestPacket();
	std::byte* buf;
	GetRecvBuffer(buf);
	std::memcpy(buf, &p, sizeof(p) - 3);
	EXPECT_FALSE(context.EnqueueRecvQ(1, buf, sizeof(p) - 3)); // invalid session
	EXPECT_EQ(WorkingCount(), 0);
	EXPECT_FALSE(context.EnqueueRecvQ(12345, buf, Net::RECV_BUFFER_SIZE + 1)); // invalid recv length
	EXPECT_EQ(WorkingCount(), 0);
	EXPECT_FALSE(context.EnqueueRecvQ(12345, buf + 1, sizeof(p) - 3)); // invalid start pointer
	EXPECT_EQ(WorkingCount(), 0);
	context.CompleteRecvIO(12345);
}

TEST_F(ClientContextTest, Disconnect) {
	auto p = GetTestPacket();
	std::byte* buf;
	GetRecvBuffer(buf);
	std::memcpy(buf, &p, sizeof(p));
	EXPECT_TRUE(context.EnqueueRecvQ(12345, buf, sizeof(p) - 1));
	Disconnect();
	EXPECT_FALSE(context.EnqueueRecvQ(12345, buf, sizeof(p) - 1));
	EXPECT_EQ(GetRecvBuffer(buf), 0);
	context.CompleteRecvIO(12345);
}
