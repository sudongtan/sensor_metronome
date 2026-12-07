# `TimedBuffer`

`#include <metronome/timed_buffer.hpp>`

A fixed-capacity ring buffer of timestamped samples, kept in time order, that answers "what was the value at time *t*?". It never allocates, never throws, and builds with `-fno-exceptions -fno-rtti`.

```cpp
#include <metronome/timed_buffer.hpp>
#include <chrono>

struct Imu {
    std::array<float, 3> accel;
    std::array<float, 3> gyro;
};

using Clock = std::chrono::steady_clock;
metronome::TimedBuffer<Imu, 256, Clock> imu;

if (imu.push({.stamp = Clock::now(), .value = reading}) != metronome::PushStatus::kOk) {
    // rejected: its stamp is older than the newest stored sample
}

if (auto s = imu.nearest(camera_stamp)) {
    use(s->stamp, s->value);
}
```

## Template parameters

`TimedBuffer<T, N, Clock>`

| Parameter | Meaning | Must satisfy |
|---|---|---|
| `T` | The value stored with each stamp | `BufferValue`: default-constructible, copy-constructible, copy-assignable and trivially destructible (see [What `T` can be](#what-t-can-be)) |
| `N` | Capacity, fixed at compile time | `N > 0` |
| `Clock` | Where stamps come from | `IntegerClock`: a full standard clock (`rep`, `period`, `duration`, `time_point`, `is_steady`, `now()`) with an integer `rep` |

A type that doesn't satisfy these is a compile error, not a runtime one.

`Clock` can be `std::chrono::steady_clock`, `std::chrono::system_clock`, or your own clock over a hardware counter. The buffer never calls `now()`: stamps are whatever you push, so results depend only on your input.

```cpp
// A microcontroller clock: microsecond ticks from a hardware timer.
struct TickClock {
    using rep = std::int64_t;
    using period = std::micro;
    using duration = std::chrono::duration<rep, period>;
    using time_point = std::chrono::time_point<TickClock>;
    static constexpr bool is_steady = true;
    static time_point now() { return time_point{duration{read_timer_us()}}; }
};
```

## Behaviour

| Situation | What happens | `push()` returns |
|---|---|---|
| Buffer not full | Sample is stored | `kOk` |
| Buffer full | Oldest sample is overwritten | `kOk` |
| Stamp older than the newest stored sample | Sample is dropped; buffer unchanged | `kRejectedOutOfOrder` |
| Stamp equal to the newest stored sample | Stored; duplicates keep insertion order | `kOk` |
| After `clear()` | Buffer is empty, so any stamp is accepted | `kOk` |

`push()` is `[[nodiscard]]`: ignoring its result is a compiler warning, because a rejected sample would otherwise vanish unnoticed. Write `(void)buf.push(s);` to ignore it on purpose.

**Wrapping counters.** Stamps are compared as plain integers, so a counter that wraps around breaks the order. For example, a 32-bit microsecond timer wraps after about 71 minutes. After the wrap every new stamp looks older than the stored ones, and every push is rejected until `clear()`. Extend such a counter to 64 bits before building stamps from it. 64-bit counters don't wrap in practice: 64-bit nanoseconds last about 292 years.

**Threads.** A `TimedBuffer` is not thread-safe. Use each buffer from one thread, or guard it with your own lock.

## Operations

| Operation | Returns | Complexity | Empty buffer / no match |
|---|---|---|---|
| `push(sample)` | `PushStatus` | O(1) | — |
| `clear()` | — | O(1) | — |
| `size()`, `empty()`, `capacity()` | count / bool | O(1) | — |
| `buf[i]` | `const Sample&`, `i = 0` is the oldest | O(1) | precondition `i < size()`, checked by `assert` in debug builds only |
| `oldest()`, `latest()` | `std::optional<Sample>` | O(1) | `nullopt` |
| `at_or_before(t)` | newest sample with stamp ≤ `t` | O(log N) | `nullopt` |
| `at_or_after(t)` | oldest sample with stamp ≥ `t` | O(log N) | `nullopt` |
| `nearest(t)` | sample with the stamp closest to `t`; on a tie, the earlier one | O(log N) | `nullopt` |
| `between(t0, t1)` | `IndexRange` `[first, last)` of the samples with `t0 ≤ stamp ≤ t1`, for use with `buf[i]` | O(log N) | empty range; also empty if `t1 < t0` |

With duplicate stamps, `at_or_before` returns the last of them and `at_or_after` the first.

All queries work for any stamp values, including the extremes of `Clock::rep`.

An `IndexRange` is only valid until the next `push()` or `clear()`.

```cpp
const auto r = imu.between(t0, t1);
for (std::size_t i = r.first; i < r.last; ++i) {
    const auto& s = imu[i];   // a reference: nothing is copied
}
```

## Cost

- **Memory:** all `N` samples live inside the object: `sizeof(TimedBuffer)` is about `N * sizeof(Sample<T, Clock>)` plus two `std::size_t`. A large buffer on a microcontroller usually belongs in static storage rather than on the stack.
- **Copies:** `push()` copies the sample in. `oldest()`, `latest()`, `at_or_before()`, `at_or_after()` and `nearest()` return a **copy** of the sample. For a small `T` (numbers, an IMU reading) that's negligible; for a large `T` it adds up. To read without copying, use `between()` with `buf[i]`, which returns references.
- **Heap:** none, for any operation. This is checked by a test.

## What `T` can be

`T` must be a plain value: something that's fine to copy and needs no cleanup when it's thrown away. In practice:

| Accepted | Refused |
|---|---|
| numbers, `enum`s | `std::string`, `std::vector` and other containers that allocate |
| plain structs of those (an IMU reading, a pose) | `std::shared_ptr`, `std::unique_ptr` |
| `std::array`, `std::pair`, `std::tuple` of those | types with a non-trivial destructor (file handles, `cv::Mat`) |
| fixed-size math types, e.g. Eigen's `Vector3d`, `Quaterniond` | dynamically sized math types, e.g. Eigen's `MatrixXd` |
| | `const` types and references |

The reason: `clear()` and overwriting don't destroy old samples, so a type that owns a resource (memory, a file) would leak or hold it too long. Rejecting such types at compile time is what keeps the buffer allocation-free.

### Storing data that can't go in the buffer: keep an index

For camera frames, point clouds or anything that owns memory, store the data somewhere you control and keep only an **index** to it in the buffer. If your storage has the same capacity and you advance its slot only when a push is accepted, the two stay in step: the buffer overwrites an index at the same moment you reuse that slot.

```cpp
constexpr std::size_t kFrames = 30;

std::array<Image, kFrames> images;                        // your storage, allocated once
metronome::TimedBuffer<std::uint32_t, kFrames, Clock> frames;
std::uint32_t next_slot = 0;

void on_frame(const Image& img, Clock::time_point stamp) {
    if (frames.push({.stamp = stamp, .value = next_slot}) == metronome::PushStatus::kOk) {
        images[next_slot] = img;                          // reuse the slot only once accepted
        next_slot = (next_slot + 1) % kFrames;
    }
}

const Image* frame_near(Clock::time_point t) {
    const auto s = frames.nearest(t);
    return s ? &images[s->value] : nullptr;
}
```

The buffer then handles all the timing: ordering, out-of-order rejection, and nearest or range lookups. Your storage only holds the data.
