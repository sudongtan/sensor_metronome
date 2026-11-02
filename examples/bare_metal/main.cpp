// Nothing here runs: this file only has to compile for a Cortex-M target with
// -fno-exceptions -fno-rtti. Include every public header as it's added.
#include <metronome/version.hpp>

extern "C" int metronome_bare_metal_check() {
    return metronome::kVersionMajor;
}
