# sensor_metronome

**`message_filters` + `tf2::BufferCore`, but standalone, heap-free and embedded-friendly.**

A small, header-only C++20 library for buffering, aligning and monitoring timestamped sensor data (IMUs, wheel encoders, range sensors, cameras) in robotics and embedded systems.

> **Status: pre-alpha, in early development.** `TimedBuffer` works and is tested; the other components are planned. The API may still change.

## Why

Robots and embedded devices read many sensors running at different rates. Before you can fuse them, you need to:

- keep a short history of each stream,
- look up "the sample at (or nearest to) time *t*", interpolating if needed,
- line up samples from several streams that never tick at exactly the same moment,
- notice when a stream goes stale, drops samples or drifts in rate.

ROS covers this with `message_filters` and `tf2`, but those depend on the ROS stack and allocate memory freely. `sensor_metronome` aims to do the same job with:

- **No heap allocation.** Capacities are template parameters.
- **No exceptions, no RTTI.** It builds with `-fno-exceptions -fno-rtti`.
- **No dependencies.** It is header-only, so you just add the include path.
- **Portability.** It targets desktop GCC/Clang/Apple Clang and `arm-none-eabi` microcontrollers.
- **Deterministic behaviour.** Results depend only on the timestamps you feed in and never on hidden clock reads.

The library doesn't talk to hardware. You bring the samples; it stores, queries, synchronizes and checks them.

## Planned components (v0.1)

| Component | What it does |
|---|---|
| `TimedBuffer<T, N, Clock>` | Fixed-capacity, time-ordered ring buffer with `latest`, `at_or_before`, `nearest`, `between`, `interpolate` |
| Interpolation customization point | Linear interpolation out of the box; plug in your own (e.g. quaternion slerp) |
| `Synchronizer` | Aligns 2+ streams by exact or approximate time, optionally interpolating to a primary stream |
| `StreamHealth` | Staleness, gap/dropout detection, measured rate and jitter |
| `RollingStats` | Mean/variance (Welford) and min/max over a time window |

Usage:

```cpp
#include <metronome/timed_buffer.hpp>

metronome::TimedBuffer<ImuReading, 256, std::chrono::steady_clock> imu;

auto status = imu.push({.stamp = stamp, .value = reading});   // fixed capacity, no allocation
if (auto s = imu.nearest(camera_stamp)) {
    use(s->value);
}
```

Full reference: [`docs/timed_buffer.md`](docs/timed_buffer.md).

## Roadmap to v0.1

- [x] Build system, CI (GCC, Clang, Apple Clang, sanitizers, `arm-none-eabi` compile check)
- [x] `TimedBuffer` with edge-case, differential and zero-allocation tests
- [ ] Time queries, interpolation, slerp example
- [ ] `Synchronizer` (exact + approximate time), checked against `message_filters` behaviour
- [ ] `StreamHealth` and `RollingStats`
- [ ] EuRoC IMU + camera demo, benchmarks
- [ ] Docs and v0.1 release

Design decisions are recorded in [`docs/design/`](docs/design/).

## Building

Header-only: to use it, add `include/` to your include path, or with CMake:

```cmake
find_package(sensor_metronome 0.1 REQUIRED)
target_link_libraries(my_app PRIVATE metronome::metronome)
```

To build and run the tests:

```bash
cmake --preset debug          # Debug + ASan/UBSan (also: release, arm)
cmake --build --preset debug
ctest --preset debug
```

Requires CMake ≥ 3.25 and a C++20 compiler: GCC ≥ 12, Clang ≥ 15, Apple Clang (Xcode ≥ 15), or `arm-none-eabi-g++`. GoogleTest is fetched automatically.

## License

TBD.
