#include <metronome/timed_buffer.hpp>

#include <cstddef>
#include <cstdint>
#include <gtest/gtest.h>
#include <limits>

using metronome::IndexRange;
using metronome::PushStatus;
using metronome::Sample;
using metronome::TimedBuffer;

namespace {

constexpr std::size_t kCap = TimedBuffer::kCapacity;

// Pushes samples with stamps first, first + step, ... (value == stamp).
void fill(TimedBuffer& buf, std::int64_t first, std::int64_t step, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        const std::int64_t t = first + (static_cast<std::int64_t>(i) * step);
        (void)buf.push({t, static_cast<double>(t)});
    }
}

} // namespace

// --- push / size -------------------------------------------------------------

TEST(TimedBuffer, StartsEmpty) {
    const TimedBuffer buf;
    EXPECT_TRUE(buf.empty());
    EXPECT_EQ(buf.size(), 0U);
    EXPECT_EQ(buf.capacity(), kCap);
    EXPECT_FALSE(buf.latest());
    EXPECT_FALSE(buf.oldest());
    EXPECT_FALSE(buf.at_or_before(0));
    EXPECT_FALSE(buf.at_or_after(0));
    EXPECT_FALSE(buf.nearest(0));
    EXPECT_TRUE(buf.between(-100, 100).empty());
}

TEST(TimedBuffer, SingleSample) {
    TimedBuffer buf;
    EXPECT_EQ(buf.push({10, 1.5}), PushStatus::kOk);
    EXPECT_EQ(buf.size(), 1U);
    EXPECT_EQ(buf.latest()->stamp, 10);
    EXPECT_EQ(buf.oldest()->stamp, 10);
    EXPECT_DOUBLE_EQ(buf.latest()->value, 1.5);
}

TEST(TimedBuffer, ExactlyFullDoesNotOverwrite) {
    TimedBuffer buf;
    for (std::size_t i = 0; i < kCap; ++i) {
        EXPECT_EQ(buf.push({static_cast<std::int64_t>(i), 0.0}), PushStatus::kOk);
    }
    EXPECT_EQ(buf.size(), kCap);
    EXPECT_EQ(buf.oldest()->stamp, 0);
    EXPECT_EQ(buf.latest()->stamp, static_cast<std::int64_t>(kCap - 1));
}

TEST(TimedBuffer, OverwritesOldestWhenFull) {
    TimedBuffer buf;
    fill(buf, 0, 1, kCap);
    EXPECT_EQ(buf.push({100, 0.0}), PushStatus::kOverwroteOldest);
    EXPECT_EQ(buf.size(), kCap);
    EXPECT_EQ(buf.oldest()->stamp, 1);
    EXPECT_EQ(buf.latest()->stamp, 100);
}

TEST(TimedBuffer, LogicalOrderSurvivesSeveralWrapArounds) {
    TimedBuffer buf;
    fill(buf, 0, 1, (3 * kCap) + 3);
    ASSERT_EQ(buf.size(), kCap);
    const std::int64_t first = static_cast<std::int64_t>((3 * kCap) + 3 - kCap);
    for (std::size_t i = 0; i < kCap; ++i) {
        EXPECT_EQ(buf[i].stamp, first + static_cast<std::int64_t>(i)) << "logical index " << i;
    }
}

TEST(TimedBuffer, RejectsOutOfOrderAndKeepsState) {
    TimedBuffer buf;
    fill(buf, 10, 10, 3); // 10, 20, 30
    EXPECT_EQ(buf.push({25, 0.0}), PushStatus::kRejectedOutOfOrder);
    EXPECT_EQ(buf.size(), 3U);
    EXPECT_EQ(buf.latest()->stamp, 30);
}

TEST(TimedBuffer, AcceptsDuplicateStampsInInsertionOrder) {
    TimedBuffer buf;
    EXPECT_EQ(buf.push({5, 1.0}), PushStatus::kOk);
    EXPECT_EQ(buf.push({5, 2.0}), PushStatus::kOk);
    EXPECT_EQ(buf.size(), 2U);
    EXPECT_DOUBLE_EQ(buf[0].value, 1.0);
    EXPECT_DOUBLE_EQ(buf[1].value, 2.0);
}

TEST(TimedBuffer, ClearEmptiesAndAllowsOlderStamps) {
    TimedBuffer buf;
    fill(buf, 100, 1, 3);
    buf.clear();
    EXPECT_TRUE(buf.empty());
    EXPECT_EQ(buf.push({1, 0.0}), PushStatus::kOk);
}

// --- time queries ------------------------------------------------------------

class TimedBufferQueries : public ::testing::Test {
  protected:
    void SetUp() override { fill(buf, 10, 10, 4); } // 10, 20, 30, 40
    TimedBuffer buf;
};

TEST_F(TimedBufferQueries, AtOrBefore) {
    EXPECT_FALSE(buf.at_or_before(9));
    EXPECT_EQ(buf.at_or_before(10)->stamp, 10);
    EXPECT_EQ(buf.at_or_before(25)->stamp, 20);
    EXPECT_EQ(buf.at_or_before(40)->stamp, 40);
    EXPECT_EQ(buf.at_or_before(1000)->stamp, 40);
}

TEST_F(TimedBufferQueries, AtOrAfter) {
    EXPECT_EQ(buf.at_or_after(-5)->stamp, 10);
    EXPECT_EQ(buf.at_or_after(10)->stamp, 10);
    EXPECT_EQ(buf.at_or_after(25)->stamp, 30);
    EXPECT_EQ(buf.at_or_after(40)->stamp, 40);
    EXPECT_FALSE(buf.at_or_after(41));
}

TEST_F(TimedBufferQueries, Nearest) {
    EXPECT_EQ(buf.nearest(-100)->stamp, 10);
    EXPECT_EQ(buf.nearest(22)->stamp, 20);
    EXPECT_EQ(buf.nearest(28)->stamp, 30);
    EXPECT_EQ(buf.nearest(25)->stamp, 20); // tie -> earlier
    EXPECT_EQ(buf.nearest(30)->stamp, 30);
    EXPECT_EQ(buf.nearest(1000)->stamp, 40);
}

TEST_F(TimedBufferQueries, Between) {
    auto r = buf.between(15, 35);
    EXPECT_EQ(r.first, 1U);
    EXPECT_EQ(r.last, 3U); // 20, 30

    r = buf.between(10, 40); // inclusive on both ends
    EXPECT_EQ(r.size(), 4U);

    EXPECT_TRUE(buf.between(41, 50).empty());
    EXPECT_TRUE(buf.between(0, 9).empty());
    EXPECT_TRUE(buf.between(21, 29).empty());
    EXPECT_TRUE(buf.between(35, 15).empty()); // reversed
}

TEST(TimedBuffer, QueriesWorkAcrossWrapAround) {
    TimedBuffer buf;
    fill(buf, 0, 10, kCap + 3); // oldest slot is no longer physical index 0
    const std::int64_t oldest = 30;
    const std::int64_t newest = static_cast<std::int64_t>((kCap + 2) * 10);
    ASSERT_EQ(buf.oldest()->stamp, oldest);
    ASSERT_EQ(buf.latest()->stamp, newest);

    EXPECT_FALSE(buf.at_or_before(oldest - 1));
    EXPECT_EQ(buf.at_or_before(75)->stamp, 70);
    EXPECT_EQ(buf.at_or_after(75)->stamp, 80);
    EXPECT_EQ(buf.nearest(newest + 50)->stamp, newest);

    const IndexRange all = buf.between(oldest, newest);
    EXPECT_EQ(all.size(), kCap);
}

TEST(TimedBuffer, QueriesWithDuplicateStamps) {
    TimedBuffer buf;
    (void)buf.push({10, 1.0});
    (void)buf.push({20, 2.0});
    (void)buf.push({20, 3.0});
    (void)buf.push({30, 4.0});

    EXPECT_DOUBLE_EQ(buf.at_or_before(20)->value, 3.0); // last of the duplicates
    EXPECT_DOUBLE_EQ(buf.at_or_after(20)->value, 2.0);  // first of the duplicates
    EXPECT_EQ(buf.between(20, 20).size(), 2U);
}

// --- boundaries --------------------------------------------------------------

// With one sample, every query has a neighbour on at most one side, so nearest()
// always takes its "only one candidate" branches. Guards against nearest()
// dereferencing an empty optional or comparing against a missing side.
TEST(TimedBuffer, NearestOnSingleSample) {
    TimedBuffer buf;
    (void)buf.push({10, 1.0});
    EXPECT_EQ(buf.nearest(-100)->stamp, 10); // only a sample after t
    EXPECT_EQ(buf.nearest(10)->stamp, 10);   // exact match
    EXPECT_EQ(buf.nearest(1000)->stamp, 10); // only a sample before t
}

// A rejected push must leave the buffer exactly as it was. Guards against a
// rejection that still bumps size_ or moves head_, which would only show up on
// the pushes that follow.
TEST(TimedBuffer, PushWorksNormallyAfterRejection) {
    TimedBuffer buf;
    fill(buf, 10, 10, 3); // 10, 20, 30
    ASSERT_EQ(buf.push({25, 0.0}), PushStatus::kRejectedOutOfOrder);

    EXPECT_EQ(buf.push({30, 0.0}), PushStatus::kOk); // equal to latest is still fine
    EXPECT_EQ(buf.push({40, 0.0}), PushStatus::kOk);
    ASSERT_EQ(buf.size(), 5U);
    const std::int64_t expected[] = {10, 20, 30, 30, 40};
    for (std::size_t i = 0; i < buf.size(); ++i) {
        EXPECT_EQ(buf[i].stamp, expected[i]) << "logical index " << i;
    }
}

// The push that takes the buffer from N-1 to N samples must still report kOk;
// only the one after that overwrites. Guards against an off-by-one in
// `size_ < kCapacity` (e.g. `<=` or `size_ + 1 < kCapacity`).
TEST(TimedBuffer, FillingFromCapacityMinusOne) {
    TimedBuffer buf;
    fill(buf, 0, 1, kCap - 1);
    ASSERT_EQ(buf.size(), kCap - 1);
    EXPECT_EQ(buf.push({100, 0.0}), PushStatus::kOk); // fills the last free slot
    EXPECT_EQ(buf.size(), kCap);
    EXPECT_EQ(buf.oldest()->stamp, 0); // nothing lost yet
    EXPECT_EQ(buf.push({200, 0.0}), PushStatus::kOverwroteOldest);
    EXPECT_EQ(buf.oldest()->stamp, 1);
}

// After a wrap, the oldest sample no longer sits in slot 0 but in slot head_.
// Querying exactly at the oldest and newest stamps hits the binary search at its
// first and last logical positions, i.e. right at the seam between head_ and
// the slot before it.
TEST(TimedBuffer, QueriesExactlyAtOldestAndNewestAfterWrap) {
    TimedBuffer buf;
    fill(buf, 0, 10, kCap + 3); // keeps the last kCap stamps: 30, 40, ...
    const std::int64_t oldest = 30;
    const std::int64_t newest = static_cast<std::int64_t>((kCap + 2) * 10);
    ASSERT_EQ(buf.oldest()->stamp, oldest);

    EXPECT_EQ(buf.at_or_before(oldest)->stamp, oldest);
    EXPECT_EQ(buf.at_or_after(oldest)->stamp, oldest);
    EXPECT_EQ(buf.nearest(oldest)->stamp, oldest);
    EXPECT_FALSE(buf.at_or_before(oldest - 1));

    EXPECT_EQ(buf.at_or_before(newest)->stamp, newest);
    EXPECT_EQ(buf.at_or_after(newest)->stamp, newest);
    EXPECT_FALSE(buf.at_or_after(newest + 1));

    const IndexRange first = buf.between(oldest, oldest);
    EXPECT_EQ(first.first, 0U);
    EXPECT_EQ(first.last, 1U);
}

// between() returns logical indices; reading them through operator[] must give
// samples in time order even when the range spans the physical end of slots_.
// With capacity 8 and 11 pushes, logical 0..4 (30..70) are in slots 3..7 and
// logical 5..7 (80..100) wrapped into slots 0..2; [55, 95] covers 60..90 and
// crosses that seam.
TEST(TimedBuffer, PartialBetweenAcrossWrap) {
    static_assert(kCap == 8, "stamps below assume capacity 8");
    TimedBuffer buf;
    fill(buf, 0, 10, kCap + 3); // keeps 30, 40, ..., 100

    const IndexRange r = buf.between(55, 95);
    ASSERT_EQ(r.size(), 4U);
    const std::int64_t expected[] = {60, 70, 80, 90};
    for (std::size_t k = 0; k < r.size(); ++k) {
        EXPECT_EQ(buf[r.first + k].stamp, expected[k]) << "k = " << k;
    }
}

// --- value limits ------------------------------------------------------------
//
// Timestamps are int64_t, so the extreme values are legal input. These cases are
// the ones that are safe today: no query below subtracts two stamps that are far
// apart. (nearest() with a sample at one extreme and t near the other overflows
// and is not covered here.)

constexpr std::int64_t kMinStamp = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kMaxStamp = std::numeric_limits<std::int64_t>::max();

// Query times at the type's limits on an ordinary buffer: everything is either
// clearly before or clearly after the stored samples. nearest() only ever has
// one side here, so it never subtracts.
TEST_F(TimedBufferQueries, QueryTimesAtTypeLimits) { // samples 10, 20, 30, 40
    EXPECT_FALSE(buf.at_or_before(kMinStamp));
    EXPECT_EQ(buf.at_or_after(kMinStamp)->stamp, 10);
    EXPECT_EQ(buf.at_or_before(kMaxStamp)->stamp, 40);
    EXPECT_FALSE(buf.at_or_after(kMaxStamp));
    EXPECT_EQ(buf.nearest(kMinStamp)->stamp, 10);
    EXPECT_EQ(buf.nearest(kMaxStamp)->stamp, 40);
    EXPECT_EQ(buf.between(kMinStamp, kMaxStamp).size(), 4U);
    EXPECT_TRUE(buf.between(kMaxStamp, kMinStamp).empty());
}

// Stored samples at the type's limits: push must accept them in order, and
// exact-match queries must find them. Comparisons (<, <=) never overflow, so
// these are safe; only subtraction is risky.
TEST(TimedBuffer, ExtremeStampsArePushedAndFound) {
    TimedBuffer buf;
    EXPECT_EQ(buf.push({kMinStamp, 1.0}), PushStatus::kOk);
    EXPECT_EQ(buf.push({0, 2.0}), PushStatus::kOk);
    EXPECT_EQ(buf.push({kMaxStamp, 3.0}), PushStatus::kOk);
    EXPECT_EQ(buf.push({kMaxStamp - 1, 0.0}), PushStatus::kRejectedOutOfOrder);

    EXPECT_EQ(buf.oldest()->stamp, kMinStamp);
    EXPECT_EQ(buf.latest()->stamp, kMaxStamp);
    EXPECT_EQ(buf.at_or_before(kMinStamp)->stamp, kMinStamp);
    EXPECT_EQ(buf.at_or_after(kMaxStamp)->stamp, kMaxStamp);
    EXPECT_EQ(buf.at_or_before(-1)->stamp, kMinStamp);
    EXPECT_EQ(buf.at_or_after(1)->stamp, kMaxStamp);
    EXPECT_EQ(buf.nearest(kMinStamp)->stamp, kMinStamp); // exact: distance 0
    EXPECT_EQ(buf.nearest(kMaxStamp)->stamp, kMaxStamp);
    EXPECT_EQ(buf.between(kMinStamp, kMaxStamp).size(), 3U);
    EXPECT_EQ(buf.between(kMaxStamp, kMaxStamp).size(), 1U);
}
