include(FetchContent)

FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.tar.gz
    URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
    SYSTEM
    FIND_PACKAGE_ARGS NAMES GTest)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# GoogleTest's own sources trip a Clang 21 warning; don't let it clutter our output.
include(CheckCXXCompilerFlag)
check_cxx_compiler_flag(-Wno-character-conversion METRONOME_HAS_WNO_CHAR_CONVERSION)
if(METRONOME_HAS_WNO_CHAR_CONVERSION AND TARGET gtest)
    target_compile_options(gtest PRIVATE -Wno-character-conversion)
    target_compile_options(gtest_main PRIVATE -Wno-character-conversion)
endif()

include(GoogleTest)

# metronome_add_test(<name> <sources>...)
function(metronome_add_test name)
    add_executable(${name} ${ARGN})
    target_link_libraries(${name} PRIVATE metronome::metronome GTest::gtest_main)
    metronome_set_warnings(${name})
    gtest_discover_tests(${name})
endfunction()

metronome_add_test(version_test version_test.cpp)
metronome_add_test(timed_buffer_test timed_buffer_test.cpp)
metronome_add_test(timed_buffer_differential_test timed_buffer_differential_test.cpp)
metronome_add_test(timed_buffer_allocation_test timed_buffer_allocation_test.cpp)
