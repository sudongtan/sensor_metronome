// Proves TimedBuffer never allocates on the heap: this binary replaces the global
// operator new/delete with versions that count calls, runs every public
// operation, and checks the count didn't move. It's a separate executable
// because replacing operator new affects the whole program.

#include <metronome/timed_buffer.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <gtest/gtest.h>
#include <new>

namespace {

// Counts only while `counting` is set, so GoogleTest's own allocations (test
// registration, failure messages) don't interfere. Single-threaded, like the
// library in v0.1.
bool counting = false;
std::size_t allocations = 0;

void* counted_alloc(std::size_t size) {
    if (counting) {
        ++allocations;
    }
    // malloc(0) may return nullptr; operator new must return a unique pointer.
    if (void* p = std::malloc(size == 0 ? 1 : size)) {
        return p;
    }
    throw std::bad_alloc{};
}

void* counted_alloc_aligned(std::size_t size, std::align_val_t align) {
    if (counting) {
        ++allocations;
    }
    const auto a = static_cast<std::size_t>(align);
    // aligned_alloc needs size to be a multiple of the alignment.
    const std::size_t rounded = ((size == 0 ? 1 : size) + a - 1) / a * a;
    if (void* p = std::aligned_alloc(a, rounded)) {
        return p;
    }
    throw std::bad_alloc{};
}

// Turns counting on for one scope and reports what happened in it.
class AllocationCounter {
  public:
    AllocationCounter() {
        allocations = 0;
        counting = true;
    }
    ~AllocationCounter() { counting = false; }
    AllocationCounter(const AllocationCounter&) = delete;
    AllocationCounter& operator=(const AllocationCounter&) = delete;
    AllocationCounter(AllocationCounter&&) = delete;
    AllocationCounter& operator=(AllocationCounter&&) = delete;

    [[nodiscard]] static std::size_t count() { return allocations; }
};

struct FakeClock {
    using rep = std::int64_t;
    using period = std::nano;
    using duration = std::chrono::duration<rep, period>;
    using time_point = std::chrono::time_point<FakeClock>;
    static constexpr bool is_steady = true;
    static time_point now();
};

constexpr FakeClock::time_point at(std::int64_t ticks) {
    return FakeClock::time_point{FakeClock::duration{ticks}};
}

// A larger value type, closer to a real sensor reading than a double.
struct Imu {
    std::array<double, 3> accel;
    std::array<double, 3> gyro;
};

// Runs every public operation of a TimedBuffer<T, N, FakeClock> through the
// interesting paths: filling, overwriting when full (wrap-around), rejecting
// out-of-order input, duplicates, every query, clear(). Returns a value derived
// from the results so the optimizer can't remove the calls in release builds.
template <typename T, std::size_t N>
std::int64_t exercise(T value) {
    metronome::TimedBuffer<T, N, FakeClock> buf;
    std::int64_t sink = 0;
    for (std::int64_t t = 0; t < static_cast<std::int64_t>(3 * N); ++t) {
        sink += static_cast<std::int64_t>(buf.push({.stamp = at(t), .value = value}));
        sink += static_cast<std::int64_t>(buf.push({.stamp = at(t), .value = value})); // duplicate
        sink +=
            static_cast<std::int64_t>(buf.push({.stamp = at(t - 1), .value = value})); // rejected
    }
    for (std::size_t i = 0; i < buf.size(); ++i) {
        sink += buf[i].stamp.time_since_epoch().count();
    }
    for (std::int64_t t = -1; t <= static_cast<std::int64_t>(3 * N); ++t) {
        sink += buf.at_or_before(at(t)).has_value() ? 1 : 0;
        sink += buf.at_or_after(at(t)).has_value() ? 1 : 0;
        sink += buf.nearest(at(t)).has_value() ? 1 : 0;
        sink += static_cast<std::int64_t>(buf.between(at(t), at(t + 2)).size());
    }
    sink += buf.oldest().has_value() ? 1 : 0;
    sink += buf.latest().has_value() ? 1 : 0;
    sink += static_cast<std::int64_t>(buf.size() + buf.capacity()) + (buf.empty() ? 1 : 0);
    buf.clear();
    sink += static_cast<std::int64_t>(buf.push({.stamp = at(-100), .value = value}));
    return sink;
}

} // namespace

// The replaced allocation functions. Every form of operator new ends up in one
// of the two counting functions; nothrow and array forms included, so no
// allocation can slip past uncounted.
void* operator new(std::size_t size) {
    return counted_alloc(size);
}
void* operator new[](std::size_t size) {
    return counted_alloc(size);
}
void* operator new(std::size_t size, std::align_val_t align) {
    return counted_alloc_aligned(size, align);
}
void* operator new[](std::size_t size, std::align_val_t align) {
    return counted_alloc_aligned(size, align);
}
void* operator new(std::size_t size, const std::nothrow_t& /*tag*/) noexcept {
    try {
        return counted_alloc(size);
    } catch (...) {
        return nullptr;
    }
}
void* operator new[](std::size_t size, const std::nothrow_t& /*tag*/) noexcept {
    try {
        return counted_alloc(size);
    } catch (...) {
        return nullptr;
    }
}
void operator delete(void* p) noexcept {
    std::free(p);
}
void operator delete[](void* p) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t /*size*/) noexcept {
    std::free(p);
}
void operator delete[](void* p, std::size_t /*size*/) noexcept {
    std::free(p);
}
void operator delete(void* p, std::align_val_t /*align*/) noexcept {
    std::free(p);
}
void operator delete[](void* p, std::align_val_t /*align*/) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t /*size*/, std::align_val_t /*align*/) noexcept {
    std::free(p);
}
void operator delete[](void* p, std::size_t /*size*/, std::align_val_t /*align*/) noexcept {
    std::free(p);
}

// Guards the guard: if the replacement weren't active (e.g. a sanitizer or
// library took precedence), every "zero allocations" result below would pass
// without proving anything.
TEST(TimedBufferAllocation, CounterSeesAllocations) {
    std::size_t seen = 0;
    {
        const AllocationCounter counter;
        // A volatile pointer stops the compiler from removing the new/delete
        // pair, which it is allowed to do (C++14 allocation elision).
        int* volatile p = new int(42);
        delete p;
        seen = AllocationCounter::count();
    }
    EXPECT_EQ(seen, 1U);
}

TEST(TimedBufferAllocation, NoHeapAllocationForAnyOperation) {
    std::size_t seen = 0;
    std::int64_t sink = 0;
    {
        const AllocationCounter counter;
        sink += exercise<double, 1>(1.5);
        sink += exercise<double, 8>(1.5);
        sink += exercise<Imu, 3>(Imu{});
        sink += exercise<Imu, 64>(Imu{});
        seen = AllocationCounter::count();
    }
    EXPECT_EQ(seen, 0U);
    EXPECT_NE(sink, 0); // uses the results, so the calls above really ran
}
