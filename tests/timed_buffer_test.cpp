#include <metronome/timed_buffer.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <gtest/gtest.h>
#include <limits>
#include <memory>
#include <ostream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using metronome::IndexRange;
using metronome::PushStatus;
using metronome::Sample;
using metronome::TimedBuffer;

namespace {

// Manual clock for tests: stamps are whatever the test says, nothing reads real
// time. now() is declared so FakeClock is a full standard clock (D-001.3), but
// never defined: calling it would fail to link, which is what we want in tests.
struct FakeClock {
    using rep = std::int64_t;
    using period = std::nano;
    using duration = std::chrono::duration<rep, period>;
    using time_point = std::chrono::time_point<FakeClock>;
    static constexpr bool is_steady = true;
    static time_point now();
};

using TimePoint = FakeClock::time_point;
using Buffer = TimedBuffer<double, 8, FakeClock>;

constexpr std::size_t kCap = 8;

// time_point's constructor is explicit, so tests spell stamps as at(10).
constexpr TimePoint at(std::int64_t ticks) {
    return TimePoint{FakeClock::duration{ticks}};
}

// Makes GoogleTest print a stamp as its tick count instead of raw bytes. Found by
// argument-dependent lookup, because FakeClock is a template argument of TimePoint.
[[maybe_unused]] void PrintTo(const TimePoint& t, std::ostream* os) {
    *os << t.time_since_epoch().count() << " ticks";
}

// Pushes samples with stamps first, first + step, ... (value == stamp).
void fill(Buffer& buf, std::int64_t first, std::int64_t step, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        const std::int64_t t = first + (static_cast<std::int64_t>(i) * step);
        (void)buf.push({at(t), static_cast<double>(t)});
    }
}

} // namespace

// --- push / size -------------------------------------------------------------

TEST(TimedBuffer, StartsEmpty) {
    const Buffer buf;
    EXPECT_TRUE(buf.empty());
    EXPECT_EQ(buf.size(), 0U);
    EXPECT_EQ(buf.capacity(), kCap);
    EXPECT_FALSE(buf.latest());
    EXPECT_FALSE(buf.oldest());
    EXPECT_FALSE(buf.at_or_before(at(0)));
    EXPECT_FALSE(buf.at_or_after(at(0)));
    EXPECT_FALSE(buf.nearest(at(0)));
    EXPECT_TRUE(buf.between(at(-100), at(100)).empty());
}

TEST(TimedBuffer, SingleSample) {
    Buffer buf;
    EXPECT_EQ(buf.push({at(10), 1.5}), PushStatus::kOk);
    EXPECT_EQ(buf.size(), 1U);
    EXPECT_EQ(buf.latest()->stamp, at(10));
    EXPECT_EQ(buf.oldest()->stamp, at(10));
    EXPECT_DOUBLE_EQ(buf.latest()->value, 1.5);
}

TEST(TimedBuffer, ExactlyFullDoesNotOverwrite) {
    Buffer buf;
    for (std::size_t i = 0; i < kCap; ++i) {
        EXPECT_EQ(buf.push({at(static_cast<std::int64_t>(i)), 0.0}), PushStatus::kOk);
    }
    EXPECT_EQ(buf.size(), kCap);
    EXPECT_EQ(buf.oldest()->stamp, at(0));
    EXPECT_EQ(buf.latest()->stamp, at(static_cast<std::int64_t>(kCap - 1)));
}

TEST(TimedBuffer, OverwritesOldestWhenFull) {
    Buffer buf;
    fill(buf, 0, 1, kCap);
    EXPECT_EQ(buf.push({at(100), 0.0}), PushStatus::kOk); // overwriting is success
    EXPECT_EQ(buf.size(), kCap);
    EXPECT_EQ(buf.oldest()->stamp, at(1));
    EXPECT_EQ(buf.latest()->stamp, at(100));
}

TEST(TimedBuffer, LogicalOrderSurvivesSeveralWrapArounds) {
    Buffer buf;
    fill(buf, 0, 1, (3 * kCap) + 3);
    ASSERT_EQ(buf.size(), kCap);
    const std::int64_t first = static_cast<std::int64_t>((3 * kCap) + 3 - kCap);
    for (std::size_t i = 0; i < kCap; ++i) {
        EXPECT_EQ(buf[i].stamp, at(first + static_cast<std::int64_t>(i))) << "logical index " << i;
    }
}

TEST(TimedBuffer, RejectsOutOfOrderAndKeepsState) {
    Buffer buf;
    fill(buf, 10, 10, 3); // 10, 20, 30
    EXPECT_EQ(buf.push({at(25), 0.0}), PushStatus::kRejectedOutOfOrder);
    EXPECT_EQ(buf.size(), 3U);
    EXPECT_EQ(buf.latest()->stamp, at(30));
}

TEST(TimedBuffer, AcceptsDuplicateStampsInInsertionOrder) {
    Buffer buf;
    EXPECT_EQ(buf.push({at(5), 1.0}), PushStatus::kOk);
    EXPECT_EQ(buf.push({at(5), 2.0}), PushStatus::kOk);
    EXPECT_EQ(buf.size(), 2U);
    EXPECT_DOUBLE_EQ(buf[0].value, 1.0);
    EXPECT_DOUBLE_EQ(buf[1].value, 2.0);
}

TEST(TimedBuffer, ClearEmptiesAndAllowsOlderStamps) {
    Buffer buf;
    fill(buf, 100, 1, 3);
    buf.clear();
    EXPECT_TRUE(buf.empty());
    EXPECT_EQ(buf.push({at(1), 0.0}), PushStatus::kOk);
}

// --- time queries ------------------------------------------------------------

class TimedBufferQueries : public ::testing::Test {
  protected:
    void SetUp() override { fill(buf, 10, 10, 4); } // 10, 20, 30, 40
    Buffer buf;
};

TEST_F(TimedBufferQueries, AtOrBefore) {
    EXPECT_FALSE(buf.at_or_before(at(9)));
    EXPECT_EQ(buf.at_or_before(at(10))->stamp, at(10));
    EXPECT_EQ(buf.at_or_before(at(25))->stamp, at(20));
    EXPECT_EQ(buf.at_or_before(at(40))->stamp, at(40));
    EXPECT_EQ(buf.at_or_before(at(1000))->stamp, at(40));
}

TEST_F(TimedBufferQueries, AtOrAfter) {
    EXPECT_EQ(buf.at_or_after(at(-5))->stamp, at(10));
    EXPECT_EQ(buf.at_or_after(at(10))->stamp, at(10));
    EXPECT_EQ(buf.at_or_after(at(25))->stamp, at(30));
    EXPECT_EQ(buf.at_or_after(at(40))->stamp, at(40));
    EXPECT_FALSE(buf.at_or_after(at(41)));
}

TEST_F(TimedBufferQueries, Nearest) {
    EXPECT_EQ(buf.nearest(at(-100))->stamp, at(10));
    EXPECT_EQ(buf.nearest(at(22))->stamp, at(20));
    EXPECT_EQ(buf.nearest(at(28))->stamp, at(30));
    EXPECT_EQ(buf.nearest(at(25))->stamp, at(20)); // tie -> earlier
    EXPECT_EQ(buf.nearest(at(30))->stamp, at(30));
    EXPECT_EQ(buf.nearest(at(1000))->stamp, at(40));
}

TEST_F(TimedBufferQueries, Between) {
    auto r = buf.between(at(15), at(35));
    EXPECT_EQ(r.first, 1U);
    EXPECT_EQ(r.last, 3U); // 20, 30

    r = buf.between(at(10), at(40)); // inclusive on both ends
    EXPECT_EQ(r.size(), 4U);

    EXPECT_TRUE(buf.between(at(41), at(50)).empty());
    EXPECT_TRUE(buf.between(at(0), at(9)).empty());
    EXPECT_TRUE(buf.between(at(21), at(29)).empty());
    EXPECT_TRUE(buf.between(at(35), at(15)).empty()); // reversed
}

TEST(TimedBuffer, QueriesWorkAcrossWrapAround) {
    Buffer buf;
    fill(buf, 0, 10, kCap + 3); // oldest slot is no longer physical index 0
    const std::int64_t oldest = 30;
    const std::int64_t newest = static_cast<std::int64_t>((kCap + 2) * 10);
    ASSERT_EQ(buf.oldest()->stamp, at(oldest));
    ASSERT_EQ(buf.latest()->stamp, at(newest));

    EXPECT_FALSE(buf.at_or_before(at(oldest - 1)));
    EXPECT_EQ(buf.at_or_before(at(75))->stamp, at(70));
    EXPECT_EQ(buf.at_or_after(at(75))->stamp, at(80));
    EXPECT_EQ(buf.nearest(at(newest + 50))->stamp, at(newest));

    const IndexRange all = buf.between(at(oldest), at(newest));
    EXPECT_EQ(all.size(), kCap);
}

TEST(TimedBuffer, QueriesWithDuplicateStamps) {
    Buffer buf;
    (void)buf.push({at(10), 1.0});
    (void)buf.push({at(20), 2.0});
    (void)buf.push({at(20), 3.0});
    (void)buf.push({at(30), 4.0});

    EXPECT_DOUBLE_EQ(buf.at_or_before(at(20))->value, 3.0); // last of the duplicates
    EXPECT_DOUBLE_EQ(buf.at_or_after(at(20))->value, 2.0);  // first of the duplicates
    EXPECT_EQ(buf.between(at(20), at(20)).size(), 2U);
}

// --- boundaries --------------------------------------------------------------

// With one sample, every query has a neighbour on at most one side, so nearest()
// always takes its "only one candidate" branches. Guards against nearest()
// dereferencing an empty optional or comparing against a missing side.
TEST(TimedBuffer, NearestOnSingleSample) {
    Buffer buf;
    (void)buf.push({at(10), 1.0});
    EXPECT_EQ(buf.nearest(at(-100))->stamp, at(10)); // only a sample after t
    EXPECT_EQ(buf.nearest(at(10))->stamp, at(10));   // exact match
    EXPECT_EQ(buf.nearest(at(1000))->stamp, at(10)); // only a sample before t
}

// A rejected push must leave the buffer exactly as it was. Guards against a
// rejection that still bumps size_ or moves head_, which would only show up on
// the pushes that follow.
TEST(TimedBuffer, PushWorksNormallyAfterRejection) {
    Buffer buf;
    fill(buf, 10, 10, 3); // 10, 20, 30
    ASSERT_EQ(buf.push({at(25), 0.0}), PushStatus::kRejectedOutOfOrder);

    EXPECT_EQ(buf.push({at(30), 0.0}), PushStatus::kOk); // equal to latest is still fine
    EXPECT_EQ(buf.push({at(40), 0.0}), PushStatus::kOk);
    ASSERT_EQ(buf.size(), 5U);
    const std::int64_t expected[] = {10, 20, 30, 30, 40};
    for (std::size_t i = 0; i < buf.size(); ++i) {
        EXPECT_EQ(buf[i].stamp, at(expected[i])) << "logical index " << i;
    }
}

// The push that takes the buffer from N-1 to N samples must not overwrite;
// only the one after that does. Guards against an off-by-one in
// `size_ < N` (e.g. `<=` or `size_ + 1 < N`).
TEST(TimedBuffer, FillingFromCapacityMinusOne) {
    Buffer buf;
    fill(buf, 0, 1, kCap - 1);
    ASSERT_EQ(buf.size(), kCap - 1);
    EXPECT_EQ(buf.push({at(100), 0.0}), PushStatus::kOk); // fills the last free slot
    EXPECT_EQ(buf.size(), kCap);
    EXPECT_EQ(buf.oldest()->stamp, at(0)); // nothing lost yet
    EXPECT_EQ(buf.push({at(200), 0.0}), PushStatus::kOk);
    EXPECT_EQ(buf.oldest()->stamp, at(1));
}

// After a wrap, the oldest sample no longer sits in slot 0 but in slot head_.
// Querying exactly at the oldest and newest stamps hits the binary search at its
// first and last logical positions, i.e. right at the seam between head_ and
// the slot before it.
TEST(TimedBuffer, QueriesExactlyAtOldestAndNewestAfterWrap) {
    Buffer buf;
    fill(buf, 0, 10, kCap + 3); // keeps the last kCap stamps: 30, 40, ...
    const std::int64_t oldest = 30;
    const std::int64_t newest = static_cast<std::int64_t>((kCap + 2) * 10);
    ASSERT_EQ(buf.oldest()->stamp, at(oldest));

    EXPECT_EQ(buf.at_or_before(at(oldest))->stamp, at(oldest));
    EXPECT_EQ(buf.at_or_after(at(oldest))->stamp, at(oldest));
    EXPECT_EQ(buf.nearest(at(oldest))->stamp, at(oldest));
    EXPECT_FALSE(buf.at_or_before(at(oldest - 1)));

    EXPECT_EQ(buf.at_or_before(at(newest))->stamp, at(newest));
    EXPECT_EQ(buf.at_or_after(at(newest))->stamp, at(newest));
    EXPECT_FALSE(buf.at_or_after(at(newest + 1)));

    const IndexRange first = buf.between(at(oldest), at(oldest));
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
    Buffer buf;
    fill(buf, 0, 10, kCap + 3); // keeps 30, 40, ..., 100

    const IndexRange r = buf.between(at(55), at(95));
    ASSERT_EQ(r.size(), 4U);
    const std::int64_t expected[] = {60, 70, 80, 90};
    for (std::size_t k = 0; k < r.size(); ++k) {
        EXPECT_EQ(buf[r.first + k].stamp, at(expected[k])) << "k = " << k;
    }
}

// --- value limits ------------------------------------------------------------
//
// FakeClock's rep is int64_t, so the extreme values are legal input. The first two
// tests never subtract stamps that are far apart; the last one does, through
// nearest()'s distance comparison.

constexpr std::int64_t kMinStamp = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kMaxStamp = std::numeric_limits<std::int64_t>::max();

// Query times at the type's limits on an ordinary buffer: everything is either
// clearly before or clearly after the stored samples. nearest() only ever has
// one side here, so it never subtracts.
TEST_F(TimedBufferQueries, QueryTimesAtTypeLimits) { // samples 10, 20, 30, 40
    EXPECT_FALSE(buf.at_or_before(at(kMinStamp)));
    EXPECT_EQ(buf.at_or_after(at(kMinStamp))->stamp, at(10));
    EXPECT_EQ(buf.at_or_before(at(kMaxStamp))->stamp, at(40));
    EXPECT_FALSE(buf.at_or_after(at(kMaxStamp)));
    EXPECT_EQ(buf.nearest(at(kMinStamp))->stamp, at(10));
    EXPECT_EQ(buf.nearest(at(kMaxStamp))->stamp, at(40));
    EXPECT_EQ(buf.between(at(kMinStamp), at(kMaxStamp)).size(), 4U);
    EXPECT_TRUE(buf.between(at(kMaxStamp), at(kMinStamp)).empty());
}

// Stored samples at the type's limits: push must accept them in order, and
// exact-match queries must find them. Comparisons (<, <=) never overflow, so
// these are safe; only subtraction is risky.
TEST(TimedBuffer, ExtremeStampsArePushedAndFound) {
    Buffer buf;
    EXPECT_EQ(buf.push({at(kMinStamp), 1.0}), PushStatus::kOk);
    EXPECT_EQ(buf.push({at(0), 2.0}), PushStatus::kOk);
    EXPECT_EQ(buf.push({at(kMaxStamp), 3.0}), PushStatus::kOk);
    EXPECT_EQ(buf.push({at(kMaxStamp - 1), 0.0}), PushStatus::kRejectedOutOfOrder);

    EXPECT_EQ(buf.oldest()->stamp, at(kMinStamp));
    EXPECT_EQ(buf.latest()->stamp, at(kMaxStamp));
    EXPECT_EQ(buf.at_or_before(at(kMinStamp))->stamp, at(kMinStamp));
    EXPECT_EQ(buf.at_or_after(at(kMaxStamp))->stamp, at(kMaxStamp));
    EXPECT_EQ(buf.at_or_before(at(-1))->stamp, at(kMinStamp));
    EXPECT_EQ(buf.at_or_after(at(1))->stamp, at(kMaxStamp));
    EXPECT_EQ(buf.nearest(at(kMinStamp))->stamp, at(kMinStamp)); // exact: distance 0
    EXPECT_EQ(buf.nearest(at(kMaxStamp))->stamp, at(kMaxStamp));
    EXPECT_EQ(buf.between(at(kMinStamp), at(kMaxStamp)).size(), 3U);
    EXPECT_EQ(buf.between(at(kMaxStamp), at(kMaxStamp)).size(), 1U);
}

// Regression: nearest() compared distances with signed subtraction, and a
// distance between stamps at opposite extremes (up to 2^64 - 1) overflows int64:
// undefined behaviour. UBSan stopped the debug run; release usually wrapped and
// returned the farther sample. t sits one tick from one end, so the right answer
// is never in doubt.
TEST(TimedBuffer, NearestDoesNotOverflowWithExtremeStamps) {
    Buffer buf;
    (void)buf.push({at(kMinStamp), 1.0});
    (void)buf.push({at(kMaxStamp), 2.0});
    EXPECT_EQ(buf.nearest(at(kMaxStamp - 1))->stamp, at(kMaxStamp));
    EXPECT_EQ(buf.nearest(at(kMinStamp + 1))->stamp, at(kMinStamp));
}

// --- template constraints (compile time) -------------------------------------
//
// The concepts on TimedBuffer and Sample are the only thing enforcing D-001.2,
// D-001.3, D-002.4 and N > 0: without them, TimedBuffer<std::string, ...> and
// N == 0 compile. Each check below asks "is this instantiation allowed?" as a
// yes/no question, so a refused type is a test result rather than a build error.
// They are checked when this file compiles; there is nothing to run.

namespace {

template <typename T, std::size_t N, typename Clock>
concept CanMakeBuffer = requires { typename TimedBuffer<T, N, Clock>; };

template <typename T, typename Clock>
concept CanMakeSample = requires { typename Sample<T, Clock>; };

// --- clocks that must be refused

// A standard clock in every respect except that rep is floating point (D-001.2).
struct FloatClock {
    using rep = double;
    using period = std::nano;
    using duration = std::chrono::duration<rep, period>;
    using time_point = std::chrono::time_point<FloatClock>;
    static constexpr bool is_steady = true;
    static time_point now();
};

// FakeClock without now(): not a full standard clock (D-001.3).
struct NoNowClock {
    using rep = std::int64_t;
    using period = std::nano;
    using duration = std::chrono::duration<rep, period>;
    using time_point = std::chrono::time_point<NoNowClock>;
    static constexpr bool is_steady = true;
};

// --- values

struct Imu {
    std::array<float, 3> accel;
    std::array<float, 3> gyro;
};

struct NoDefaultCtor {
    explicit NoDefaultCtor(int v) : v_(v) {}
    int v_;
};

} // namespace

// Clocks (D-001.1 to .3).
static_assert(CanMakeBuffer<double, 8, FakeClock>);
static_assert(CanMakeBuffer<double, 8, std::chrono::steady_clock>);
static_assert(CanMakeBuffer<double, 8, std::chrono::system_clock>);
static_assert(!CanMakeBuffer<double, 8, FloatClock>);
static_assert(!CanMakeBuffer<double, 8, NoNowClock>);
static_assert(!CanMakeBuffer<double, 8, int>);

// Capacity.
static_assert(CanMakeBuffer<double, 1, FakeClock>);
static_assert(!CanMakeBuffer<double, 0, FakeClock>);
// capacity() is usable at compile time, e.g. as an array size.
static_assert(Buffer::capacity() == kCap);
static_assert(TimedBuffer<double, 1, FakeClock>::capacity() == 1);

// Values that must be accepted (D-002.4): inline data, no owned resources.
static_assert(CanMakeBuffer<int, 8, FakeClock>);
static_assert(CanMakeBuffer<std::int64_t, 8, FakeClock>);
static_assert(CanMakeBuffer<Imu, 8, FakeClock>);
static_assert(CanMakeBuffer<std::array<double, 3>, 8, FakeClock>);
static_assert(CanMakeBuffer<std::pair<int, double>, 8, FakeClock>);
static_assert(CanMakeBuffer<std::tuple<int, double, float>, 8, FakeClock>);

// Values that must be refused (D-002.4).
static_assert(!CanMakeBuffer<std::string, 8, FakeClock>);         // owns heap memory
static_assert(!CanMakeBuffer<std::vector<double>, 8, FakeClock>); // owns heap memory
static_assert(!CanMakeBuffer<std::shared_ptr<int>, 8, FakeClock>);
static_assert(!CanMakeBuffer<std::unique_ptr<int>, 8, FakeClock>); // also not copyable
static_assert(!CanMakeBuffer<NoDefaultCtor, 8, FakeClock>);
static_assert(!CanMakeBuffer<const double, 8, FakeClock>); // not copy-assignable
static_assert(!CanMakeBuffer<double&, 8, FakeClock>);

// Sample applies the same rules on its own.
static_assert(CanMakeSample<double, FakeClock>);
static_assert(!CanMakeSample<std::string, FakeClock>);
static_assert(!CanMakeSample<double, FloatClock>);
