#include <gtest/gtest.h>

import <vector>;
import Net.IOCP.Overlapped;
import Net.ClientContext.SendQueue;
import Net.Config;

namespace {
	constexpr uint64_t SESSION = 1;

	Net::EnqueueSendResult Enqueue(Net::SendQueue::Access& queue) {
		return queue.Enqueue(Net::SendItem{});
	}
}

TEST(SendQueueTest, SendQueueFull) {
	Net::SendQueue sendQueue;
	sendQueue.Open(SESSION);
	auto queue = sendQueue.Lock(SESSION);
	EXPECT_EQ(Enqueue(queue), Net::EnqueueSendResult::Ready);
	for (int i = 0; i < Net::SEND_QUEUE_SIZE-2; i++) {
		EXPECT_EQ(Enqueue(queue), Net::EnqueueSendResult::Queued);
	}
	EXPECT_EQ(Enqueue(queue), Net::EnqueueSendResult::QueueFull);
}

TEST(SendQueueTest, SendQueueEmpty) {
	Net::SendQueue sendQueue;
	sendQueue.Open(SESSION);
	auto queue = sendQueue.Lock(SESSION);
	bool closeReady = false;
	std::vector<Net::SendItem> batch;
	EXPECT_FALSE(queue.TakeBatch(batch, closeReady));
	EXPECT_TRUE(batch.empty());
	EXPECT_FALSE(closeReady);
}

TEST(SendQueueTest, BatchTakesQueuedItemsUpToLimit) {
	Net::SendQueue sendQueue;
	sendQueue.Open(SESSION);
	auto queue = sendQueue.Lock(SESSION);
	bool closeReady = false;
	for (int i = 0; i < Net::MAX_SEND_BATCH + 1; i++)
		Enqueue(queue);

	std::vector<Net::SendItem> first;
	EXPECT_TRUE(queue.TakeBatch(first, closeReady));
	EXPECT_EQ(first.size(), Net::MAX_SEND_BATCH);

	std::vector<Net::SendItem> second;
	EXPECT_TRUE(queue.TakeBatch(second, closeReady));
	EXPECT_EQ(second.size(), 1u);

	std::vector<Net::SendItem> empty;
	EXPECT_FALSE(queue.TakeBatch(empty, closeReady));
}

TEST(SendQueueTest, InFlight) {
	Net::SendQueue sendQueue;
	sendQueue.Open(SESSION);
	auto queue = sendQueue.Lock(SESSION);
	bool closeReady = false;
	for (int i = 0; i < Net::MAX_IN_FLIGHT_SENDS; i++) {
		Enqueue(queue);
		std::vector<Net::SendItem> batch;
		EXPECT_TRUE(queue.TakeBatch(batch, closeReady));
	}
	EXPECT_EQ(Enqueue(queue), Net::EnqueueSendResult::Queued);
	std::vector<Net::SendItem> blocked;
	EXPECT_FALSE(queue.TakeBatch(blocked, closeReady));

	EXPECT_TRUE(queue.Complete(closeReady));
	std::vector<Net::SendItem> resumed;
	EXPECT_TRUE(queue.TakeBatch(resumed, closeReady));
	EXPECT_EQ(resumed.size(), 1u);
}

TEST(SendQueueTest, ReleasePostingReportsWhetherCompletionWillResume) {
	Net::SendQueue sendQueue;
	sendQueue.Open(SESSION);
	auto queue = sendQueue.Lock(SESSION);
	EXPECT_EQ(Enqueue(queue), Net::EnqueueSendResult::Ready);
	EXPECT_FALSE(queue.ReleasePosting());

	bool closeReady = false;
	EXPECT_EQ(Enqueue(queue), Net::EnqueueSendResult::Ready);
	std::vector<Net::SendItem> batch;
	EXPECT_TRUE(queue.TakeBatch(batch, closeReady));
	EXPECT_EQ(Enqueue(queue), Net::EnqueueSendResult::Queued);
	EXPECT_TRUE(queue.ReleasePosting());
}

TEST(SendQueueTest, CloseWhenIdle) {
	Net::SendQueue sendQueue;
	sendQueue.Open(SESSION);
	auto queue = sendQueue.Lock(SESSION);
	EXPECT_TRUE(queue.RequestClose());
	EXPECT_EQ(Enqueue(queue), Net::EnqueueSendResult::Failed);
}

TEST(SendQueueTest, CloseAfterLastSendCompletes) {
	Net::SendQueue sendQueue;
	sendQueue.Open(SESSION);
	auto queue = sendQueue.Lock(SESSION);
	bool closeReady = false;
	EXPECT_EQ(Enqueue(queue), Net::EnqueueSendResult::Ready);
	std::vector<Net::SendItem> batch;
	EXPECT_TRUE(queue.TakeBatch(batch, closeReady));

	EXPECT_FALSE(queue.RequestClose());
	std::vector<Net::SendItem> empty;
	EXPECT_FALSE(queue.TakeBatch(empty, closeReady));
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
