#include <gtest/gtest.h>

import <span>;
import Net.ClientContext.RingBuffer;

namespace {
	uint16_t Rear(Net::RingBuffer& buf, std::span<std::byte> fragment) {
		return static_cast<uint16_t>(fragment.data() - buf.GetStartPtr() + fragment.size() - 1);
	}
}

TEST(RingBufferTest, InitStatus) {
	Net::RingBuffer buf{ 4 };
	ASSERT_NE(buf.GetStartPtr(), nullptr);
}

TEST(RingBufferTest, AcquireBuffer) {
	Net::RingBuffer buf{ 4 };
	auto fragment = buf.TryAcquireBuffer(2);
	EXPECT_EQ(fragment.size(), 2);
	EXPECT_EQ(fragment.data(), buf.GetStartPtr());
	EXPECT_EQ(Rear(buf, fragment), 1);

	fragment = buf.TryAcquireBuffer(1);
	EXPECT_EQ(fragment.size(), 1);
	EXPECT_EQ(fragment.data(), buf.GetStartPtr() + 2);
	EXPECT_EQ(Rear(buf, fragment), 2);
}

TEST(RingBufferTest, AcquireBufferZeroLen) {
	Net::RingBuffer buf{ 4 };
	EXPECT_TRUE(buf.TryAcquireBuffer(0).empty());
	EXPECT_EQ(buf.TryAcquireBuffer(4).size(), 4);
}

TEST(RingBufferTest, AcquireBufferExhausted) {
	Net::RingBuffer buf{ 4 };
	EXPECT_EQ(buf.TryAcquireBuffer(4).size(), 4);
	EXPECT_TRUE(buf.TryAcquireBuffer(2).empty());
}

TEST(RingBufferTest, AcquireBufferRemaining) {
	Net::RingBuffer buf{ 4 };
	EXPECT_EQ(buf.TryAcquireBuffer(3).size(), 3);
	auto fragment = buf.TryAcquireBuffer(4);
	EXPECT_EQ(fragment.size(), 1);
	EXPECT_EQ(fragment.data(), buf.GetStartPtr() + 3);
}

TEST(RingBufferTest, AcquireAtLastPtr) {
	Net::RingBuffer buf{ 4 };
	auto fragment = buf.TryAcquireBuffer(4);
	ASSERT_EQ(fragment.size(), 4);
	ASSERT_TRUE(buf.Release(0, Rear(buf, fragment)));
	EXPECT_EQ(buf.TryAcquireBuffer(4).size(), 4);
}

TEST(RingBufferTest, ReleaseBuffer) {
	Net::RingBuffer buf{ 4 };
	auto first = buf.TryAcquireBuffer(2);
	ASSERT_EQ(first.size(), 2);
	ASSERT_TRUE(buf.Release(0, 0)); // byte 1 remains in use
	// Three bytes are free in total, but only two are contiguous before wrap.
	auto next = buf.TryAcquireBuffer(4);
	ASSERT_EQ(next.size(), 2);
	EXPECT_EQ(next.data(), buf.GetStartPtr() + 2);
	EXPECT_FALSE(buf.Release(2, Rear(buf, next))); // release must follow ownership order
	auto wrapped = buf.TryAcquireBuffer(4);
	ASSERT_EQ(wrapped.size(), 1);
	EXPECT_EQ(wrapped.data(), buf.GetStartPtr());
	EXPECT_TRUE(buf.TryAcquireBuffer(1).empty());
	ASSERT_TRUE(buf.Release(Rear(buf, first), Rear(buf, first)));
	ASSERT_TRUE(buf.Release(2, Rear(buf, next)));
	ASSERT_TRUE(buf.Release(0, Rear(buf, wrapped)));
	EXPECT_EQ(buf.TryAcquireBuffer(4).size(), 3);
	EXPECT_EQ(buf.TryAcquireBuffer(4).size(), 1); // all four bytes were returned
}

TEST(RingBufferTest, ReleaseRejectsInvalidRange) {
	Net::RingBuffer buf{ 4 };
	auto fragment = buf.TryAcquireBuffer(2);
	ASSERT_EQ(fragment.size(), 2);
	EXPECT_FALSE(buf.Release(3, Rear(buf, fragment)));
	EXPECT_FALSE(buf.Release(0, Rear(buf, fragment) + 1));
}

TEST(RingBufferTest, ReleaseLeftOver) {
	Net::RingBuffer buf{ 4 };
	ASSERT_EQ(buf.TryAcquireBuffer(3).size(), 3);
	buf.ReleaseLeftOver(2, true); // 2바이트 사용, 1바이트 반납
	EXPECT_EQ(buf.TryAcquireBuffer(4).size(), 2);
}
