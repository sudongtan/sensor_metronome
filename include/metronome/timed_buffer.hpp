#pragma once

#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <type_traits>

namespace metronome {

// A clock whose stamps can be stored: a full standard clock (rep, period,
// duration, time_point, is_steady, now()) with an integer rep. Floating-point
// reps are refused because equal stamps must compare equal exactly.
// std::chrono::steady_clock and system_clock satisfy it; so does a user clock
// over a hardware tick counter.
// Checks the members itself: std::chrono::is_clock_v is missing from some
// supported standard libraries (older versions of Apple's libc++).
template <typename Clock>
concept IntegerClock = requires {
    typename Clock::rep;
    typename Clock::period;
    typename Clock::duration;
    typename Clock::time_point;
    Clock::is_steady;
    Clock::now();
} && std::is_integral_v<typename Clock::rep>;

// A value type a TimedBuffer can hold: default-constructible,
// copy-constructible, copy-assignable and trivially destructible. In practice:
// inline data such as numbers, plain structs, std::array, std::pair and
// std::tuple of those. Types that own resources (std::string, std::vector,
// smart pointers) are refused: clear() forgets samples without destroying them.
template <typename T>
concept BufferValue = std::is_default_constructible_v<T> && std::is_copy_constructible_v<T> &&
                      std::is_copy_assignable_v<T> && std::is_trivially_destructible_v<T>;

// One timestamped value. stamp is when the value was measured, in Clock's time.
template <BufferValue T, IntegerClock Clock>
struct Sample {
    typename Clock::time_point stamp;
    T value;
};

// Result of TimedBuffer::push().
enum class PushStatus : std::uint8_t {
    kOk,                 // stored (on a full buffer, the oldest sample was overwritten)
    kRejectedOutOfOrder, // not stored: stamp older than the newest sample; buffer unchanged
};

// Half-open range [first, last) of logical indices, oldest = 0. Ranges from
// TimedBuffer::between() always have first <= last.
struct IndexRange {
    std::size_t first;
    std::size_t last;

    // O(1). Never fails for a range with first <= last.
    [[nodiscard]] std::size_t size() const { return last - first; }
    // O(1). Never fails.
    [[nodiscard]] bool empty() const { return first == last; }
};

// Fixed-capacity ring buffer of samples kept in non-decreasing stamp order.
// Logical index 0 is the oldest sample, size() - 1 the newest.
// - T: the value type (see BufferValue).
// - N: capacity, fixed at compile time; N == 0 is refused. All N samples are
//   stored inside the object, so sizeof grows with N and nothing is allocated.
// - Clock: where stamps come from (see IntegerClock).
// Cost: push() copies the sample in; oldest(), latest() and the time queries
// return a copy (std::optional<SampleType>), so for a large T prefer
// between() + operator[], which returns a reference. Never allocates.
template <BufferValue T, std::size_t N, IntegerClock Clock>
    requires(N > 0)
class TimedBuffer {
  public:
    using TimePoint = typename Clock::time_point; // type of every stamp and query time
    using SampleType = Sample<T, Clock>;          // what push() takes and queries return

    // --- Capacity ----------------------------------------------------------------

    // All O(1); none can fail. capacity() is N and usable at compile time.
    [[nodiscard]] std::size_t size() const { return size_; }
    [[nodiscard]] bool empty() const { return size_ == 0; }
    [[nodiscard]] static constexpr std::size_t capacity() { return N; }

    // --- Element access ----------------------------------------------------------

    // O(1). Precondition: i < size(). Asserted in debug builds; unchecked with NDEBUG.
    [[nodiscard]] const SampleType& operator[](std::size_t i) const {
        assert(i < size_ && "TimedBuffer index out of bounds");
        return slots_[physical(i)];
    }

    // O(1). Empty buffer: nullopt.
    [[nodiscard]] std::optional<SampleType> oldest() const {
        if (empty()) {
            return std::nullopt;
        }
        return (*this)[0];
    }

    // O(1). Empty buffer: nullopt.
    [[nodiscard]] std::optional<SampleType> latest() const {
        if (empty()) {
            return std::nullopt;
        }
        return newest();
    }

    // --- Time queries ------------------------------------------------------------
    //
    // None can fail; a query with no matching sample returns nullopt (or an empty
    // range). Any query time is valid, including the extremes of Clock::rep.

    // O(log N). Newest sample with stamp <= t; nullopt if t is before oldest().
    [[nodiscard]] std::optional<SampleType> at_or_before(TimePoint t) const {
        const std::size_t i = upper_bound(t);
        if (i == 0) {
            return std::nullopt;
        }
        return (*this)[i - 1];
    }

    // O(log N). Oldest sample with stamp >= t; nullopt if t is after latest().
    [[nodiscard]] std::optional<SampleType> at_or_after(TimePoint t) const {
        const std::size_t i = lower_bound(t);
        if (i == size_) {
            return std::nullopt;
        }
        return (*this)[i];
    }

    // O(log N). Sample whose stamp is closest to t; on a tie the earlier one.
    // Empty buffer: nullopt. Correct for any stamps, including the extremes of
    // Clock::rep: distances are computed without overflow.
    [[nodiscard]] std::optional<SampleType> nearest(TimePoint t) const {
        const auto before = at_or_before(t);
        const auto after = at_or_after(t);
        if (!before) {
            return after;
        }
        if (!after) {
            return before;
        }
        // before <= t <= after, so both distances are non-negative and fit in
        // uint64 (at most 2^64 - 1). Unsigned subtraction wraps modulo 2^64, so it
        // is defined and gives the true distance; signed subtraction could overflow.
        const auto count = [](TimePoint p) {
            return static_cast<std::uint64_t>(p.time_since_epoch().count());
        };
        const std::uint64_t d_before = count(t) - count(before->stamp);
        const std::uint64_t d_after = count(after->stamp) - count(t);
        return (d_before <= d_after) ? before : after;
    }

    // O(log N). Logical indices of samples with t0 <= stamp <= t1, for use with
    // operator[]. Empty if t1 < t0. Invalidated by the next push() or clear().
    [[nodiscard]] IndexRange between(TimePoint t0, TimePoint t1) const {
        if (t1 < t0) {
            return {.first = 0, .last = 0};
        }
        return {.first = lower_bound(t0), .last = upper_bound(t1)};
    }

    // --- Modifiers ---------------------------------------------------------------

    // O(1). Never fails for in-order input. Only compares stamps, so any stamp
    // value is valid, including the extremes of Clock::rep.
    // - Full buffer: the oldest sample is overwritten (still kOk).
    // - Stamp older than latest(): sample is dropped (kRejectedOutOfOrder).
    // - Stamp equal to latest(): accepted; duplicates keep insertion order.
    [[nodiscard]] PushStatus push(SampleType sample) {
        if (size_ > 0 && sample.stamp < newest().stamp) {
            return PushStatus::kRejectedOutOfOrder;
        }
        if (size_ < N) {
            slots_[physical(size_)] = sample;
            ++size_;
            return PushStatus::kOk;
        }
        slots_[head_] = sample;
        head_ = (head_ + 1) % N;
        return PushStatus::kOk;
    }

    // O(1). Forgets all samples; they are not destroyed (see BufferValue).
    void clear() {
        head_ = 0;
        size_ = 0;
    }

  private:
    // --- Index helpers -----------------------------------------------------------

    // Logical index (0 = oldest) -> slot in slots_.
    [[nodiscard]] std::size_t physical(std::size_t logical) const { return (head_ + logical) % N; }

    // Precondition: !empty().
    [[nodiscard]] const SampleType& newest() const { return (*this)[size_ - 1]; }

    // First logical index with stamp >= t (size() if none).
    [[nodiscard]] std::size_t lower_bound(TimePoint t) const {
        std::size_t lo = 0;
        std::size_t hi = size_;
        while (lo < hi) {
            const std::size_t mid = lo + ((hi - lo) / 2);
            if ((*this)[mid].stamp < t) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        return lo;
    }

    // First logical index with stamp > t (size() if none).
    [[nodiscard]] std::size_t upper_bound(TimePoint t) const {
        std::size_t lo = 0;
        std::size_t hi = size_;
        while (lo < hi) {
            const std::size_t mid = lo + ((hi - lo) / 2);
            if ((*this)[mid].stamp <= t) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        return lo;
    }

    // --- Data --------------------------------------------------------------------

    std::array<SampleType, N> slots_{};
    std::size_t head_ = 0; // slot of the oldest sample
    std::size_t size_ = 0;
};

} // namespace metronome
