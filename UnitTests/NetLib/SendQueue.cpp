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
	EXPECT_FALSE(sendQueue.TakeNext().has_value());
}

TEST(SendQueueTest, InFlight) {
	Net::SendQueue sendQueue;
	EXPECT_EQ(sendQueue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Ready);
	for (int i = 0; i < Net::MAX_IN_FLIGHT_SENDS; i++)
		EXPECT_EQ(sendQueue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Queued);
	for (int i = 0; i < Net::MAX_IN_FLIGHT_SENDS; i++)
		EXPECT_TRUE(sendQueue.TakeNext().has_value());
	EXPECT_FALSE(sendQueue.TakeNext().has_value());
	EXPECT_EQ(sendQueue.Enqueue(new Net::STOverlappedEx()), Net::EnqueueSendResult::Queued);
	EXPECT_TRUE(sendQueue.Complete());
	EXPECT_TRUE(sendQueue.TakeNext().has_value());
	EXPECT_FALSE(sendQueue.TakeNext().has_value());
}