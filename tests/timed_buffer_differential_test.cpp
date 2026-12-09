// Differential test: drives TimedBuffer and a deliberately simple reference model
// with the same long, random sequence of operations and checks that they always
// agree. The example tests in timed_buffer_test.cpp cover the cases someone
// thought of; this one looks for the cases nobody did. Run it under the debug
// preset so UBSan also checks every operation for overflow.

#include <metronome/timed_buffer.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <gtest/gtest.h>
#include <limits>
#include <numeric>
#include <optional>
#include <ostream>
#include <random>
#include <string>
#include <vector>

using metronome::IndexRange;
using metronome::PushStatus;

namespace {

// Same manual clock as timed_buffer_test.cpp.
struct FakeClock {
    using rep = std::int64_t;
    using period = std::nano;
    using duration = std::chrono::duration<rep, period>;
    using time_point = std::chrono::time_point<FakeClock>;
    static constexpr bool is_steady = true;
    static time_point now();
};

using TimePoint = FakeClock::time_point;

// The value is a running push counter, so two samples with the same stamp can
// still be told apart: the models must agree on *which* duplicate they return.
using Value = std::int64_t;
using SampleT = metronome::Sample<Value, FakeClock>;

template <std::size_t N>
using Buffer = metronome::TimedBuffer<Value, N, FakeClock>;

constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();

constexpr TimePoint at(std::int64_t ticks) {
    return TimePoint{FakeClock::duration{ticks}};
}
constexpr std::int64_t ticks(TimePoint t) {
    return t.time_since_epoch().count();
}

std::string describe(const std::optional<SampleT>& s) {
    if (!s) {
        return "none";
    }
    return "{stamp " + std::to_string(ticks(s->stamp)) + ", value " + std::to_string(s->value) +
           "}";
}

bool same(const std::optional<SampleT>& a, const std::optional<SampleT>& b) {
    if (a.has_value() != b.has_value()) {
        return false;
    }
    return !a || (a->stamp == b->stamp && a->value == b->value);
}

// --- reference model ---------------------------------------------------------
//
// The same behaviour as TimedBuffer (D-002.1, D-002.2, D-002.5), written to be
// obviously correct rather than fast: a std::vector kept oldest-first, linear
// scans for every query. It shares none of TimedBuffer's tricks (ring indices,
// binary search, unsigned distances), so it can't share their bugs either.
// std::vector is fine here: the no-allocation rule applies to the library only.
class Reference {
  public:
    explicit Reference(std::size_t capacity) : capacity_(capacity) {}

    PushStatus push(const SampleT& s) {
        if (!samples_.empty() && s.stamp < samples_.back().stamp) {
            return PushStatus::kRejectedOutOfOrder;
        }
        if (samples_.size() == capacity_) {
            samples_.erase(samples_.begin());
        }
        samples_.push_back(s);
        return PushStatus::kOk;
    }

    void clear() { samples_.clear(); }

    [[nodiscard]] std::size_t size() const { return samples_.size(); }
    [[nodiscard]] const SampleT& operator[](std::size_t i) const { return samples_[i]; }

    [[nodiscard]] std::optional<SampleT> oldest() const {
        if (samples_.empty()) {
            return std::nullopt;
        }
        return samples_.front();
    }

    [[nodiscard]] std::optional<SampleT> latest() const {
        if (samples_.empty()) {
            return std::nullopt;
        }
        return samples_.back();
    }

    // Newest sample with stamp <= t: scan from the newest end.
    [[nodiscard]] std::optional<SampleT> at_or_before(TimePoint t) const {
        for (auto it = samples_.rbegin(); it != samples_.rend(); ++it) {
            if (it->stamp <= t) {
                return *it;
            }
        }
        return std::nullopt;
    }

    // Oldest sample with stamp >= t: scan from the oldest end.
    [[nodiscard]] std::optional<SampleT> at_or_after(TimePoint t) const {
        for (const SampleT& s : samples_) {
            if (s.stamp >= t) {
                return s;
            }
        }
        return std::nullopt;
    }

    // Deliberately a different method from TimedBuffer's: with b <= t <= a, the
    // earlier sample wins iff t - b <= a - t, i.e. 2t <= a + b, i.e. (t being an
    // integer) t <= floor((a + b) / 2). std::midpoint(b, a) computes exactly that
    // floor, without overflow, because it rounds towards its first argument.
    [[nodiscard]] std::optional<SampleT> nearest(TimePoint t) const {
        const auto before = at_or_before(t);
        const auto after = at_or_after(t);
        if (!before) {
            return after;
        }
        if (!after) {
            return before;
        }
        return ticks(t) <= std::midpoint(ticks(before->stamp), ticks(after->stamp)) ? before
                                                                                    : after;
    }

    // first = how many samples are before t0; last = how many are at or before t1.
    [[nodiscard]] IndexRange between(TimePoint t0, TimePoint t1) const {
        if (t1 < t0) {
            return {.first = 0, .last = 0};
        }
        std::size_t first = 0;
        std::size_t last = 0;
        for (const SampleT& s : samples_) {
            first += (s.stamp < t0) ? 1U : 0U;
            last += (s.stamp <= t1) ? 1U : 0U;
        }
        return {.first = first, .last = last};
    }

  private:
    std::vector<SampleT> samples_;
    std::size_t capacity_;
};

// --- random input --------------------------------------------------------------
//
// std::mt19937_64's output sequence is fixed by the standard, so the same seed
// gives the same run on every platform. std::uniform_int_distribution is not
// (libc++ and libstdc++ map numbers differently), so a failure seen on Linux CI
// might not reproduce on a Mac. Hence the hand-rolled helpers below; their
// slight modulo bias doesn't matter for a test.
class Rng {
  public:
    explicit Rng(std::uint64_t seed) : engine_(seed) {}

    // Uniform-ish in [0, n). Precondition: n > 0.
    std::uint64_t below(std::uint64_t n) { return engine_() % n; }

    // true with probability percent / 100.
    bool chance(std::uint64_t percent) { return below(100) < percent; }

    // In [-spread, spread].
    std::int64_t small(std::uint64_t spread) {
        return static_cast<std::int64_t>(below((2 * spread) + 1)) -
               static_cast<std::int64_t>(spread);
    }

    // Any int64 at all. The conversion wraps modulo 2^64, which is defined (C++20).
    std::int64_t any() { return static_cast<std::int64_t>(engine_()); }

  private:
    std::mt19937_64 engine_;
};

// a + b, clamped to [kMin, kMax]. The generator itself must not overflow, or the
// test would have the very bug it is looking for.
std::int64_t add_clamped(std::int64_t a, std::int64_t b) {
    if (b > 0 && a > kMax - b) {
        return kMax;
    }
    if (b < 0 && a < kMin - b) {
        return kMin;
    }
    return a + b;
}

// A stamp at or near one of the type's limits.
std::int64_t extreme(Rng& rng) {
    const std::int64_t offset = static_cast<std::int64_t>(rng.below(3));
    return rng.chance(50) ? kMin + offset : kMax - offset;
}

// Next stamp to push: mostly in order with small steps (0 makes duplicates),
// sometimes backwards (rejected), sometimes extreme or anywhere at all.
std::int64_t push_stamp(Rng& rng, const Reference& ref) {
    const std::int64_t last = (ref.size() > 0) ? ticks(ref.latest()->stamp) : 0;
    const std::uint64_t roll = rng.below(100);
    if (roll < 70) {
        return add_clamped(last, static_cast<std::int64_t>(rng.below(4)));
    }
    if (roll < 80) {
        return add_clamped(last, -1 - static_cast<std::int64_t>(rng.below(3)));
    }
    if (roll < 90) {
        return extreme(rng);
    }
    return rng.any();
}

// A time to query: mostly on or right next to a stored stamp, where off-by-one
// bugs live, otherwise extreme or anywhere at all.
std::int64_t query_stamp(Rng& rng, const Reference& ref) {
    const std::uint64_t roll = rng.below(100);
    if (roll < 60 && ref.size() > 0) {
        const auto i = static_cast<std::size_t>(rng.below(ref.size()));
        return add_clamped(ticks(ref[i].stamp), rng.small(2));
    }
    if (roll < 80) {
        return extreme(rng);
    }
    return rng.any();
}

// --- the test driver -----------------------------------------------------------

template <std::size_t N>
void expect_same_state(const Buffer<N>& real, const Reference& ref) {
    ASSERT_EQ(real.size(), ref.size());
    EXPECT_EQ(real.empty(), ref.size() == 0);
    EXPECT_TRUE(same(real.oldest(), ref.oldest()))
        << "oldest: real " << describe(real.oldest()) << ", reference " << describe(ref.oldest());
    EXPECT_TRUE(same(real.latest(), ref.latest()))
        << "latest: real " << describe(real.latest()) << ", reference " << describe(ref.latest());
    for (std::size_t i = 0; i < ref.size(); ++i) {
        EXPECT_TRUE(same(real[i], ref[i]))
            << "[" << i << "]: real " << describe(real[i]) << ", reference " << describe(ref[i]);
    }
}

template <std::size_t N>
void expect_same_queries(const Buffer<N>& real, const Reference& ref, TimePoint t) {
    EXPECT_TRUE(same(real.at_or_before(t), ref.at_or_before(t)))
        << "at_or_before(" << ticks(t) << "): real " << describe(real.at_or_before(t))
        << ", reference " << describe(ref.at_or_before(t));
    EXPECT_TRUE(same(real.at_or_after(t), ref.at_or_after(t)))
        << "at_or_after(" << ticks(t) << "): real " << describe(real.at_or_after(t))
        << ", reference " << describe(ref.at_or_after(t));
    EXPECT_TRUE(same(real.nearest(t), ref.nearest(t)))
        << "nearest(" << ticks(t) << "): real " << describe(real.nearest(t)) << ", reference "
        << describe(ref.nearest(t));
}

template <std::size_t N>
void expect_same_between(const Buffer<N>& real, const Reference& ref, TimePoint t0, TimePoint t1) {
    const IndexRange r = real.between(t0, t1);
    const IndexRange m = ref.between(t0, t1);
    EXPECT_TRUE(r.first == m.first && r.last == m.last)
        << "between(" << ticks(t0) << ", " << ticks(t1) << "): real [" << r.first << ", " << r.last
        << "), reference [" << m.first << ", " << m.last << ")";
}

// One run: `steps` random operations on a capacity-N buffer. After each push or
// clear, compares the whole state, then a few random queries. Stops at the first
// disagreement; the trace names the capacity, seed and step, so the failing
// sequence can be replayed exactly.
template <std::size_t N>
void run(std::uint64_t seed, std::size_t steps) {
    Buffer<N> real;
    Reference ref(N);
    Rng rng(seed);
    Value next_value = 0;

    for (std::size_t step = 0; step < steps; ++step) {
        SCOPED_TRACE("capacity " + std::to_string(N) + ", seed " + std::to_string(seed) +
                     ", step " + std::to_string(step));

        if (rng.chance(2)) {
            real.clear();
            ref.clear();
        } else {
            const SampleT s{.stamp = at(push_stamp(rng, ref)), .value = next_value++};
            const PushStatus expected = ref.push(s);
            EXPECT_EQ(real.push(s), expected) << "push(" << describe(s) << ")";
        }

        expect_same_state(real, ref);
        for (int q = 0; q < 4; ++q) {
            expect_same_queries(real, ref, at(query_stamp(rng, ref)));
        }
        // Random order, so reversed ranges (t1 < t0) are covered too.
        expect_same_between(real, ref, at(query_stamp(rng, ref)), at(query_stamp(rng, ref)));

        if (::testing::Test::HasFailure()) {
            return;
        }
    }
}

constexpr std::uint64_t kSeed = 20261202;
constexpr std::size_t kSteps = 5000;

} // namespace

// Capacity 1 is the smallest ring (every push overwrites); 2 and 3 wrap after
// very few pushes; 8 matches the example tests.
TEST(TimedBufferDifferential, Capacity1) {
    run<1>(kSeed, kSteps);
}
TEST(TimedBufferDifferential, Capacity2) {
    run<2>(kSeed, kSteps);
}
TEST(TimedBufferDifferential, Capacity3) {
    run<3>(kSeed, kSteps);
}
TEST(TimedBufferDifferential, Capacity8) {
    run<8>(kSeed, kSteps);
}
