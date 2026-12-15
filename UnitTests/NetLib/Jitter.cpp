#include <gtest/gtest.h>

import Net.ClientContext.Jitter;

namespace {
	void Settle(Net::Jitter& jitter, uint64_t rtt, int samples) {
		for (int i = 0; i < samples; ++i)
			jitter.IsSpike(rtt);
	}
}

TEST(JitterTest, FirstSampleIsNotSpike) {
	Net::Jitter jitter;
	EXPECT_FALSE(jitter.IsSpike(1000));
}

TEST(JitterTest, SteadyRttIsNotSpike) {
	Net::Jitter jitter;
	Settle(jitter, 100, 10);
	EXPECT_FALSE(jitter.IsSpike(100));
	EXPECT_FALSE(jitter.IsSpike(110));
}

TEST(JitterTest, DetectsSpikeAgainstPreviousEstimate) {
	Net::Jitter jitter;
	Settle(jitter, 100, 10);
	EXPECT_TRUE(jitter.IsSpike(500));
	EXPECT_FALSE(jitter.IsSpike(100));
}
