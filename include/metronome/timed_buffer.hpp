#pragma once

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace metronome {

// First, deliberately non-generic cut: double values, int64 tick stamps,
// fixed capacity, one hardcoded policy. Generalized once D-001 (clock model)
// and D-002 (policies) are decided.

struct Sample {
    std::int64_t stamp;
    double value;
};

enum class PushStatus : std::uint8_t {
    kOk,
    kOverwroteOldest,
    kRejectedOutOfOrder,
};

// Half-open range [first, last) of logical indices, oldest = 0.
struct IndexRange {
    std::size_t first;
    std::size_t last;

    [[nodiscard]] std::size_t size() const { return last - first; }
    [[nodiscard]] bool empty() const { return first == last; }
};

// Fixed-capacity ring buffer of samples kept in non-decreasing stamp order.
// Logical index 0 is the oldest sample, size() - 1 the newest.
class TimedBuffer {
  public:
    static constexpr std::size_t kCapacity = 8;

    // --- Capacity ----------------------------------------------------------------

    [[nodiscard]] std::size_t size() const { return size_; }
    [[nodiscard]] bool empty() const { return size_ == 0; }
    [[nodiscard]] static std::size_t capacity() { return kCapacity; }

    // --- Element access ----------------------------------------------------------

    // O(1). Precondition: i < size(). Asserted in debug builds; unchecked with NDEBUG.
    [[nodiscard]] const Sample& operator[](std::size_t i) const {
        assert(i < size_ && "TimedBuffer index out of bounds");
        return slots_[physical(i)];
    }

    // O(1). Empty buffer: nullopt.
    [[nodiscard]] std::optional<Sample> oldest() const {
        if (empty()) {
            return std::nullopt;
        }
        return (*this)[0];
    }

    // O(1). Empty buffer: nullopt.
    [[nodiscard]] std::optional<Sample> latest() const {
        if (empty()) {
            return std::nullopt;
        }
        return newest();
    }

    // --- Time queries ------------------------------------------------------------

    // O(log N). Newest sample with stamp <= t; nullopt if t is before oldest().
    [[nodiscard]] std::optional<Sample> at_or_before(std::int64_t t) const {
        const std::size_t i = upper_bound(t);
        if (i == 0) {
            return std::nullopt;
        }
        return (*this)[i - 1];
    }

    // O(log N). Oldest sample with stamp >= t; nullopt if t is after latest().
    [[nodiscard]] std::optional<Sample> at_or_after(std::int64_t t) const {
        const std::size_t i = lower_bound(t);
        if (i == size_) {
            return std::nullopt;
        }
        return (*this)[i];
    }

    // O(log N). Sample whose stamp is closest to t; on a tie the earlier one.
    // Empty buffer: nullopt. Distances must fit in int64 (not checked).
    [[nodiscard]] std::optional<Sample> nearest(std::int64_t t) const {
        const auto before = at_or_before(t);
        const auto after = at_or_after(t);
        if (!before) {
            return after;
        }
        if (!after) {
            return before;
        }
        return (t - before->stamp <= after->stamp - t) ? before : after;
    }

    // O(log N). Logical indices of samples with t0 <= stamp <= t1, for use with
    // operator[]. Empty if t1 < t0. Invalidated by the next push() or clear().
    [[nodiscard]] IndexRange between(std::int64_t t0, std::int64_t t1) const {
        if (t1 < t0) {
            return {.first = 0, .last = 0};
        }
        return {.first = lower_bound(t0), .last = upper_bound(t1)};
    }

    // --- Modifiers ---------------------------------------------------------------

    // O(1). Never fails for in-order input.
    // - Full buffer: the oldest sample is overwritten (kOverwroteOldest).
    // - Stamp older than latest(): sample is dropped (kRejectedOutOfOrder).
    // - Stamp equal to latest(): accepted; duplicates keep insertion order.
    [[nodiscard]] PushStatus push(Sample sample) {
        if (size_ > 0 && sample.stamp < newest().stamp) {
            return PushStatus::kRejectedOutOfOrder;
        }
        if (size_ < kCapacity) {
            slots_[physical(size_)] = sample;
            ++size_;
            return PushStatus::kOk;
        }
        slots_[head_] = sample;
        head_ = (head_ + 1) % kCapacity;
        return PushStatus::kOverwroteOldest;
    }

    // O(1).
    void clear() {
        head_ = 0;
        size_ = 0;
    }

  private:
    // --- Index helpers -----------------------------------------------------------

    // Logical index (0 = oldest) -> slot in slots_.
    [[nodiscard]] std::size_t physical(std::size_t logical) const {
        return (head_ + logical) % kCapacity;
    }

    // Precondition: !empty().
    [[nodiscard]] const Sample& newest() const { return (*this)[size_ - 1]; }

    // First logical index with stamp >= t (size() if none).
    [[nodiscard]] std::size_t lower_bound(std::int64_t t) const {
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
    [[nodiscard]] std::size_t upper_bound(std::int64_t t) const {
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

    std::array<Sample, kCapacity> slots_{};
    std::size_t head_ = 0; // slot of the oldest sample
    std::size_t size_ = 0;
};

} // namespace metronome
