#include <winsock2.h>
#include <cstdint>
#include <gtest/gtest.h>

import Net.Initializer;
import Net.Session.Socket;
import Net.IOCP.Overlapped;

namespace {
	constexpr uint64_t SESSION = 1;
	constexpr uint64_t NEXT_SESSION = 2;

	bool IsSocketOpen(SOCKET sock) {
		int type = 0;
		int length = sizeof(type);
		return getsockopt(sock, SOL_SOCKET, SO_TYPE, reinterpret_cast<char*>(&type), &length) == 0;
	}
}

class SessionSocketTest : public ::testing::Test {
protected:
	void SetUp() override {
		ASSERT_EQ(winsock.GetStartupError(), 0);
	}

	static SOCKET CreateSocket() {
		return WSASocket(AF_INET, SOCK_STREAM, IPPROTO_TCP, nullptr, 0, WSA_FLAG_OVERLAPPED);
	}

	Net::Initializer::Winsock winsock;
	Net::SessionSocket socket;
	Net::STOverlappedEx work;
};

TEST_F(SessionSocketTest, RejectsPostBeforeOpen) {
	EXPECT_EQ(socket.Send(SESSION, work), Net::SocketPostResult::Closed);
	EXPECT_EQ(socket.Recv(SESSION, work), Net::SocketPostResult::Closed);
	EXPECT_FALSE(socket.Close(SESSION));
}

TEST_F(SessionSocketTest, ClosesHandleOnceForItsOwnSession) {
	const SOCKET sock = CreateSocket();
	ASSERT_NE(sock, INVALID_SOCKET);
	socket.Open(sock, SESSION);

	EXPECT_FALSE(socket.Close(NEXT_SESSION));
	EXPECT_TRUE(IsSocketOpen(sock));

	EXPECT_TRUE(socket.Close(SESSION));
	EXPECT_FALSE(IsSocketOpen(sock));
	EXPECT_FALSE(socket.Close(SESSION));
}

TEST_F(SessionSocketTest, RejectsPostAfterClose) {
	const SOCKET sock = CreateSocket();
	ASSERT_NE(sock, INVALID_SOCKET);
	socket.Open(sock, SESSION);
	ASSERT_TRUE(socket.Close(SESSION));

	EXPECT_EQ(socket.Send(SESSION, work), Net::SocketPostResult::Closed);
	EXPECT_EQ(socket.Recv(SESSION, work), Net::SocketPostResult::Closed);
}

TEST_F(SessionSocketTest, ReusedSlotRejectsPreviousSession) {
	const SOCKET first = CreateSocket();
	ASSERT_NE(first, INVALID_SOCKET);
	socket.Open(first, SESSION);
	ASSERT_TRUE(socket.Close(SESSION));

	const SOCKET second = CreateSocket();
	ASSERT_NE(second, INVALID_SOCKET);
	socket.Open(second, NEXT_SESSION);

	EXPECT_EQ(socket.Send(SESSION, work), Net::SocketPostResult::Closed);
	EXPECT_EQ(socket.Recv(SESSION, work), Net::SocketPostResult::Closed);
	EXPECT_FALSE(socket.Close(SESSION));
	EXPECT_TRUE(IsSocketOpen(second));

	EXPECT_TRUE(socket.Close(NEXT_SESSION));
	EXPECT_FALSE(IsSocketOpen(second));
}

TEST_F(SessionSocketTest, CloseIfOpenClosesAnySession) {
	const SOCKET sock = CreateSocket();
	ASSERT_NE(sock, INVALID_SOCKET);
	socket.Open(sock, SESSION);

	socket.CloseIfOpen();
	EXPECT_FALSE(IsSocketOpen(sock));
	EXPECT_FALSE(socket.Close(SESSION));
	socket.CloseIfOpen();
}
