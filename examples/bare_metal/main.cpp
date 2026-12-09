// Nothing here runs: this file only has to compile for a Cortex-M target with
// -fno-exceptions -fno-rtti. Include every public header as it's added.
#include <metronome/timed_buffer.hpp>
#include <metronome/version.hpp>

#include <chrono>
#include <cstdint>
#include <ratio>

namespace {

// What a firmware clock looks like: microsecond ticks from a hardware timer.
// now() is declared but not defined, because nothing here calls it; real
// firmware would read the timer register in it.
struct TickClock {
    using rep = std::int64_t;
    using period = std::micro;
    using duration = std::chrono::duration<rep, period>;
    using time_point = std::chrono::time_point<TickClock>;
    // The standard requires this exact name, so the kCamelCase rule can't apply.
    static constexpr bool is_steady = true; // NOLINT(readability-identifier-naming)
    static time_point now();
};

constexpr TickClock::time_point at(std::int64_t ticks) {
    return TickClock::time_point{TickClock::duration{ticks}};
}

} // namespace

extern "C" int metronome_bare_metal_check() {
    metronome::TimedBuffer<double, 8, TickClock> buf;
    (void)buf.push({.stamp = at(1), .value = 0.5});
    const auto s = buf.nearest(at(2));
    return metronome::kVersionMajor +
           (s ? static_cast<int>(s->stamp.time_since_epoch().count()) : 0);
}
