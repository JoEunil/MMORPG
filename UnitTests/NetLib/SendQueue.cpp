#include <gtest/gtest.h>

import Net.IOCP.Overlapped.Pool;
import Base.Queue.Ring;
import Net.ClientContext.SendQueue;
import Net.Config;

namespace {
	constexpr uint64_t SESSION = 1;
}

TEST(SendQueueTest, SendQueueFull) {
	Net::SendQueue sendQueue;
	sendQueue.Open(SESSION);
	auto queue = sendQueue.Lock(SESSION);
	EXPECT_EQ(queue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Ready);
	for (int i = 0; i < Net::SEND_QUEUE_SIZE-2; i++) {
		EXPECT_EQ(queue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Queued);
	}
	EXPECT_EQ(queue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::QueueFull);
}

TEST(SendQueueTest, SendQueueEmpty) {
	Net::SendQueue sendQueue;
	sendQueue.Open(SESSION);
	auto queue = sendQueue.Lock(SESSION);
	bool closeReady = false;
	EXPECT_FALSE(queue.TakeNext(closeReady).has_value());
	EXPECT_FALSE(closeReady);
}

TEST(SendQueueTest, InFlight) {
	Net::SendQueue sendQueue;
	sendQueue.Open(SESSION);
	auto queue = sendQueue.Lock(SESSION);
	bool closeReady = false;
	EXPECT_EQ(queue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Ready);
	for (int i = 0; i < Net::MAX_IN_FLIGHT_SENDS; i++)
		EXPECT_EQ(queue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Queued);
	for (int i = 0; i < Net::MAX_IN_FLIGHT_SENDS; i++)
		EXPECT_TRUE(queue.TakeNext(closeReady).has_value());
	EXPECT_FALSE(queue.TakeNext(closeReady).has_value());
	EXPECT_EQ(queue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Queued);
	EXPECT_TRUE(queue.Complete(closeReady));
	EXPECT_TRUE(queue.TakeNext(closeReady).has_value());
	EXPECT_FALSE(queue.TakeNext(closeReady).has_value());
}

TEST(SendQueueTest, CloseWhenIdle) {
	Net::SendQueue sendQueue;
	sendQueue.Open(SESSION);
	auto queue = sendQueue.Lock(SESSION);
	EXPECT_TRUE(queue.RequestClose());
	EXPECT_EQ(queue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Failed);
}

TEST(SendQueueTest, CloseAfterLastSendCompletes) {
	Net::SendQueue sendQueue;
	sendQueue.Open(SESSION);
	auto queue = sendQueue.Lock(SESSION);
	bool closeReady = false;
	EXPECT_EQ(queue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Ready);
	EXPECT_TRUE(queue.TakeNext(closeReady).has_value());

	EXPECT_FALSE(queue.RequestClose());
	EXPECT_FALSE(queue.TakeNext(closeReady).has_value());
	EXPECT_FALSE(closeReady);

	EXPECT_FALSE(queue.Complete(closeReady));
	EXPECT_TRUE(closeReady);

	EXPECT_FALSE(queue.RequestClose());
}

TEST(SendQueueTest, LockRejectsOtherSession) {
	Net::SendQueue sendQueue;
	EXPECT_FALSE(sendQueue.Lock(SESSION));
	sendQueue.Open(SESSION);
	EXPECT_FALSE(sendQueue.Lock(SESSION + 1));
	EXPECT_TRUE(sendQueue.Lock(SESSION));
}
