#include <gtest/gtest.h>

import <vector>;
import <algorithm>;
import <memory>;

import Base.Queue.NonBlockingBackPressure;
import Base.Queue.BackPressurePolicy;

TEST(NonBlockingBackPressureQueueTest, DegradedPathDropsDroppableAndDefersImportant) {
	Base::NonBlockingBackPressureQueue<int, 2, 4> queue;

	int one = 1;
	int two = 2;
	int important = 3;
	int droppable = 4;
	int nextImportant = 5;

	EXPECT_EQ(queue.Enqueue(one, Base::Priority::Droppable), Base::EnqueueResult::Queued);
	EXPECT_EQ(queue.Enqueue(two, Base::Priority::Droppable), Base::EnqueueResult::Queued);
	EXPECT_EQ(queue.Enqueue(important, Base::Priority::Important), Base::EnqueueResult::Queued);
	EXPECT_EQ(queue.Enqueue(droppable, Base::Priority::Droppable), Base::EnqueueResult::Rejected);
	EXPECT_EQ(queue.Enqueue(nextImportant, Base::Priority::Important), Base::EnqueueResult::Queued);

	std::vector<int> drained;
	int out = 0;
	while (queue.Dequeue(out)) {
		drained.push_back(out);
	}

	EXPECT_EQ(drained, (std::vector<int>{ 1, 2, 3, 5 }));

	int recovered = 6;
	EXPECT_EQ(queue.Enqueue(recovered, Base::Priority::Droppable), Base::EnqueueResult::Queued);
	ASSERT_TRUE(queue.Dequeue(out));
	EXPECT_EQ(out, 6);
}

TEST(NonBlockingBackPressureQueueTest, EmptyQueueReturnsFalse) {
	Base::NonBlockingBackPressureQueue<int, 2, 2> queue;
	int out = 0;
	EXPECT_FALSE(queue.Dequeue(out));
}

TEST(NonBlockingBackPressureQueueTest, FixedDeferPreservesMoveOnlyWorkAndRecovers) {
	Base::NonBlockingBackPressureQueue<std::unique_ptr<int>, 2, 32> queue;
	for (int value = 0; value < 34; ++value) {
		auto item = std::make_unique<int>(value);
		ASSERT_EQ(queue.EnqueueDeferred(std::move(item)), Base::EnqueueResult::Queued);
		EXPECT_EQ(item, nullptr);
	}
	auto rejected = std::make_unique<int>(99);
	EXPECT_EQ(queue.Enqueue(std::move(rejected)), Base::EnqueueResult::Rejected);
	ASSERT_NE(rejected, nullptr);
	EXPECT_EQ(*rejected, 99);

	std::vector<int> received;
	std::unique_ptr<int> item;
	while (queue.Dequeue(item)) received.push_back(*item);
	std::sort(received.begin(), received.end());
	ASSERT_EQ(received.size(), 34);
	for (int value = 0; value < 34; ++value) EXPECT_EQ(received[value], value);
	ASSERT_EQ(queue.Enqueue(std::move(rejected)), Base::EnqueueResult::Queued);
	ASSERT_TRUE(queue.Dequeue(item));
	EXPECT_EQ(*item, 99);
}

TEST(NonBlockingBackPressureQueueTest, DurableLog) {
	int logged = 0;
	Base::NonBlockingBackPressureQueue<int, 2, 2> queue;
	queue.SetDurableLog([&](const int& item) {
			logged = item;
			return Base::EnqueueResult::AppendedToRecoveryLog;
	});

	int one = 1;
	int two = 2;
	int three = 3;
	int four = 4;
	EXPECT_EQ(queue.Enqueue(one, Base::Priority::Important), Base::EnqueueResult::Queued);
	EXPECT_EQ(queue.Enqueue(two, Base::Priority::DurableOnOverflow), Base::EnqueueResult::Queued);
	EXPECT_EQ(queue.Enqueue(three, Base::Priority::Important), Base::EnqueueResult::Queued);
	EXPECT_EQ(queue.Enqueue(four, Base::Priority::DurableOnOverflow), Base::EnqueueResult::Queued);
	EXPECT_EQ(logged, 0);

	// 복구 로그가 있어도 Important는 defer에서 멈춘다.
	EXPECT_EQ(queue.Enqueue(5, Base::Priority::Important), Base::EnqueueResult::Rejected);
	EXPECT_EQ(logged, 0);
	EXPECT_EQ(queue.Enqueue(6, Base::Priority::DurableOnOverflow), Base::EnqueueResult::AppendedToRecoveryLog);
	EXPECT_EQ(logged, 6);

	queue.SetDurableLog([](const int&) { return Base::EnqueueResult::Rejected; });
	EXPECT_EQ(queue.Enqueue(7, Base::Priority::DurableOnOverflow), Base::EnqueueResult::Rejected);
	queue.SetDurableLog({});
	EXPECT_EQ(queue.Enqueue(8, Base::Priority::DurableOnOverflow), Base::EnqueueResult::Rejected);
	std::vector<int> received;
	int out = 0;
	while (queue.Dequeue(out)) received.push_back(out);
	std::sort(received.begin(), received.end());
	EXPECT_EQ(received, (std::vector<int>{1, 2, 3, 4}));
}
