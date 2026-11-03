// Nothing here runs: this file only has to compile for a Cortex-M target with
// -fno-exceptions -fno-rtti. Include every public header as it's added.
#include <metronome/timed_buffer.hpp>
#include <metronome/version.hpp>

extern "C" int metronome_bare_metal_check() {
    metronome::TimedBuffer buf;
    (void)buf.push({.stamp = 1, .value = 0.5});
    const auto s = buf.nearest(2);
    return metronome::kVersionMajor + (s ? static_cast<int>(s->stamp) : 0);
}
