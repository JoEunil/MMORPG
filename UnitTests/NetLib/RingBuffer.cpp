#include <gtest/gtest.h>

import Net.ClientContext.RingBuffer;

TEST(RingBufferTest, InitStatus) {
	Net::RingBuffer buf{ 4 };
	ASSERT_NE(buf.GetStartPtr(), nullptr);
}

TEST(RingBufferTest, AcquireBuffer) {
	Net::RingBuffer buf{ 4 };
	Net::BufferFragment fragment;
	EXPECT_EQ(buf.TryAcquireBuffer(fragment, 2), 2);
	EXPECT_EQ(fragment.startPtr, buf.GetStartPtr());
	EXPECT_EQ(fragment.rear, 1);

	EXPECT_EQ(buf.TryAcquireBuffer(fragment, 1), 1);
	EXPECT_EQ(fragment.startPtr, buf.GetStartPtr() + 2);
	EXPECT_EQ(fragment.rear, 2);
}

TEST(RingBufferTest, AcquireBufferZeroLen) {
	Net::RingBuffer buf{ 4 };
	Net::BufferFragment fragment;
	EXPECT_EQ(buf.TryAcquireBuffer(fragment, 0), 0);
	EXPECT_EQ(fragment.startPtr, buf.GetStartPtr());
	EXPECT_EQ(buf.TryAcquireBuffer(fragment, 4), 4);
}

TEST(RingBufferTest, AcquireBufferExhausted) {
	Net::RingBuffer buf{ 4 };
	Net::BufferFragment fragment;
	EXPECT_EQ(buf.TryAcquireBuffer(fragment, 4), 4);
	EXPECT_EQ(buf.TryAcquireBuffer(fragment, 2), 0);
	EXPECT_EQ(fragment.startPtr, buf.GetStartPtr());
}

TEST(RingBufferTest, AcquireBufferRemaining) {
	Net::RingBuffer buf{ 4 };
	Net::BufferFragment fragment;
	EXPECT_EQ(buf.TryAcquireBuffer(fragment, 3), 3);
	EXPECT_EQ(buf.TryAcquireBuffer(fragment, 4), 1);
	EXPECT_EQ(fragment.startPtr, buf.GetStartPtr() + 3);
}

TEST(RingBufferTest, AcquireAtLastPtr) {
	Net::RingBuffer buf{ 4 };
	Net::BufferFragment fragment;
	ASSERT_EQ(buf.TryAcquireBuffer(fragment, 4), 4);
	ASSERT_TRUE(buf.Release(0, fragment.rear));
	EXPECT_EQ(buf.TryAcquireBuffer(fragment, 4), 4);
}

TEST(RingBufferTest, ReleaseBuffer) {
	Net::RingBuffer buf{ 4 };
	Net::BufferFragment first, next, wrapped, exhausted;
	ASSERT_EQ(buf.TryAcquireBuffer(first, 2), 2);
	ASSERT_TRUE(buf.Release(0, 0)); // byte 1 remains in use
	// Three bytes are free in total, but only two are contiguous before wrap.
	ASSERT_EQ(buf.TryAcquireBuffer(next, 4), 2);
	EXPECT_EQ(next.startPtr, buf.GetStartPtr() + 2);
	EXPECT_FALSE(buf.Release(2, next.rear)); // release must follow ownership order
	ASSERT_EQ(buf.TryAcquireBuffer(wrapped, 4), 1);
	EXPECT_EQ(wrapped.startPtr, buf.GetStartPtr());
	EXPECT_EQ(buf.TryAcquireBuffer(exhausted, 1), 0);
	ASSERT_TRUE(buf.Release(first.rear, first.rear));
	ASSERT_TRUE(buf.Release(2, next.rear));
	ASSERT_TRUE(buf.Release(0, wrapped.rear));
	EXPECT_EQ(buf.TryAcquireBuffer(next, 4), 3);
	EXPECT_EQ(buf.TryAcquireBuffer(wrapped, 4), 1); // all four bytes were returned
}

TEST(RingBufferTest, ReleaseRejectsInvalidRange) {
	Net::RingBuffer buf{ 4 };
	Net::BufferFragment fragment;
	ASSERT_EQ(buf.TryAcquireBuffer(fragment, 2), 2);
	EXPECT_FALSE(buf.Release(3, fragment.rear));
	EXPECT_FALSE(buf.Release(0, fragment.rear + 1));
}

TEST(RingBufferTest, ReleaseLeftOver) {
	Net::RingBuffer buf{ 4 };
	Net::BufferFragment fragment;
	ASSERT_EQ(buf.TryAcquireBuffer(fragment, 3), 3);
	buf.ReleaseLeftOver(2, true); // 2바이트 사용, 1바이트 반납
	EXPECT_EQ(buf.TryAcquireBuffer(fragment, 4), 2);
}