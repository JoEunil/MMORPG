#include <gtest/gtest.h>

import Net.IOCP.Overlapped.Pool;
import Base.Queue.Ring;
import Net.ClientContext.SendQueue;
import Net.Config;

TEST(SendQueueTest, SendQueueFull) {
	Net::SendQueue sendQueue;
	EXPECT_EQ(sendQueue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Ready);
	for (int i = 0; i < Net::SEND_QUEUE_SIZE-2; i++) {
		EXPECT_EQ(sendQueue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Queued);
	}
	EXPECT_EQ(sendQueue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::QueueFull);
}

TEST(SendQueueTest, SendQueueEmpty) {
	Net::SendQueue sendQueue;
	bool closeReady = false;
	EXPECT_FALSE(sendQueue.TakeNext(closeReady).has_value());
	EXPECT_FALSE(closeReady);
}

TEST(SendQueueTest, InFlight) {
	Net::SendQueue sendQueue;
	bool closeReady = false;
	EXPECT_EQ(sendQueue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Ready);
	for (int i = 0; i < Net::MAX_IN_FLIGHT_SENDS; i++)
		EXPECT_EQ(sendQueue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Queued);
	for (int i = 0; i < Net::MAX_IN_FLIGHT_SENDS; i++)
		EXPECT_TRUE(sendQueue.TakeNext(closeReady).has_value());
	EXPECT_FALSE(sendQueue.TakeNext(closeReady).has_value());
	EXPECT_EQ(sendQueue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Queued);
	EXPECT_TRUE(sendQueue.Complete(closeReady));
	EXPECT_TRUE(sendQueue.TakeNext(closeReady).has_value());
	EXPECT_FALSE(sendQueue.TakeNext(closeReady).has_value());
}

TEST(SendQueueTest, CloseWhenIdle) {
	Net::SendQueue sendQueue;
	EXPECT_TRUE(sendQueue.RequestClose());
	EXPECT_EQ(sendQueue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Failed);
}

TEST(SendQueueTest, CloseAfterLastSendCompletes) {
	Net::SendQueue sendQueue;
	bool closeReady = false;
	EXPECT_EQ(sendQueue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Ready);
	EXPECT_TRUE(sendQueue.TakeNext(closeReady).has_value());

	EXPECT_FALSE(sendQueue.RequestClose());
	EXPECT_FALSE(sendQueue.TakeNext(closeReady).has_value());
	EXPECT_FALSE(closeReady);

	EXPECT_FALSE(sendQueue.Complete(closeReady));
	EXPECT_TRUE(closeReady);

	EXPECT_FALSE(sendQueue.RequestClose());
}
