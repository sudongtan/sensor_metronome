# Compile-only check: every public header must build with no exceptions and no
# RTTI. Built on the host as well, so the check runs without the ARM toolchain.
add_library(metronome_bare_metal OBJECT main.cpp)
target_link_libraries(metronome_bare_metal PRIVATE metronome::metronome)
target_compile_options(metronome_bare_metal PRIVATE -fno-exceptions -fno-rtti)
metronome_set_warnings(metronome_bare_metal)
