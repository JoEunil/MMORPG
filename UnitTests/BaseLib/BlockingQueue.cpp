#include <gtest/gtest.h>

import <memory>;

import Base.Queue.Blocking;

struct TestItem {
	int item1;
	int item2;
};

TEST(BlockingQueueTest, BasicOperation) {
	Base::BlockingQueue<TestItem, 8, true> queue;
	TestItem item { 12, 34 };
	EXPECT_TRUE(queue.push(item));
	EXPECT_TRUE(queue.push(TestItem { 56, 78 }));

	TestItem poppedItem;
	EXPECT_TRUE(queue.pop(poppedItem));
	EXPECT_EQ(poppedItem.item1, 12);
	EXPECT_EQ(poppedItem.item2, 34);
	EXPECT_TRUE(queue.pop(poppedItem));
	EXPECT_EQ(poppedItem.item1, 56);
	EXPECT_EQ(poppedItem.item2, 78);
}

TEST(BlockingQueueTest, unique_ptr) {
	Base::BlockingQueue<std::unique_ptr<TestItem>, 4, true> queue;
	std::unique_ptr<TestItem> item1(new TestItem(10, 13));
	std::unique_ptr<TestItem> item2(new TestItem(20, 23));
	std::unique_ptr<TestItem> item3(new TestItem(30, 33));
	std::unique_ptr<TestItem> item4(new TestItem(40, 43));
	std::unique_ptr<TestItem> item5(new TestItem(50, 53));

	EXPECT_TRUE(queue.push(std::move(item1)));
	EXPECT_TRUE(queue.push(std::move(item2)));
	EXPECT_TRUE(queue.push(std::move(item3)));
	EXPECT_TRUE(queue.push(std::move(item4)));
	EXPECT_FALSE(queue.push(std::move(item5)));
	EXPECT_EQ(item1, nullptr);
	EXPECT_EQ(item2, nullptr);
	EXPECT_EQ(item3, nullptr);
	EXPECT_EQ(item4, nullptr);
	EXPECT_EQ(item5->item1, 50);
	EXPECT_EQ(item5->item2, 53);

	std::unique_ptr<TestItem> poppedItem;
	for (int expected = 10; expected <= 40; expected += 10) {
		ASSERT_TRUE(queue.pop(poppedItem));
		EXPECT_EQ(poppedItem->item1, expected);
	}
	queue.Stop();
	EXPECT_FALSE(queue.pop(poppedItem));
}

TEST(BlockingQueueTest, Drain) {
	Base::BlockingQueue<TestItem, 8, true> queue;
	TestItem item{ 12, 34 };
	EXPECT_TRUE(queue.push(item));

	queue.Stop();

	EXPECT_TRUE(queue.push(item)); // push는 성공하지만, semaphore에서는 차단되기 때문에 permit이 증가하지 않는다.

	TestItem poppedItem;
	EXPECT_TRUE(queue.pop(poppedItem));
	EXPECT_EQ(poppedItem.item1, item.item1);
	EXPECT_EQ(poppedItem.item2, item.item2);
	EXPECT_FALSE(queue.pop(poppedItem));
}

TEST(BlockingQueueTest, RejectedPushDoesNotAddPermit) {
	constexpr int ItemCount = 8;
	Base::BlockingQueue<TestItem, ItemCount, true> queue;
	for (int i = 0; i < ItemCount; ++i)
		ASSERT_TRUE(queue.push(TestItem{ i, i }));
	EXPECT_FALSE(queue.push(TestItem{ ItemCount, ItemCount }));

	queue.Stop();

	TestItem item{};
	for (int i = 0; i < ItemCount; ++i) {
		ASSERT_TRUE(queue.pop(item));
		EXPECT_EQ(item.item1, i);
	}
	EXPECT_FALSE(queue.pop(item)); // permit이 남았다면 빈 큐에서 pop을 기다리며 멈춘다.
}
