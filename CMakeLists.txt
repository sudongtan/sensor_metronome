cmake_minimum_required(VERSION 3.25)

project(sensor_metronome
    VERSION 0.1.0
    DESCRIPTION "Heap-free buffering, alignment and monitoring of timestamped sensor data"
    LANGUAGES CXX)

option(METRONOME_BUILD_TESTS    "Build unit tests"                         ${PROJECT_IS_TOP_LEVEL})
option(METRONOME_BUILD_EXAMPLES "Build examples"                           ${PROJECT_IS_TOP_LEVEL})
option(METRONOME_SANITIZE       "Build tests with ASan + UBSan"            OFF)

if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
endif()

include(GNUInstallDirs)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(warnings)
include(sanitizers)

# --- Library ---------------------------------------------------------------
add_library(sensor_metronome INTERFACE)
add_library(sensor_metronome::sensor_metronome ALIAS sensor_metronome)
add_library(metronome::metronome ALIAS sensor_metronome)

target_include_directories(sensor_metronome INTERFACE
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(sensor_metronome INTERFACE cxx_std_20)

# --- Subprojects -----------------------------------------------------------
if(CMAKE_CROSSCOMPILING)
    # Cross builds (arm-none-eabi) only check that the library compiles bare-metal.
    add_subdirectory(examples/bare_metal)
else()
    if(METRONOME_BUILD_TESTS)
        enable_testing()
        add_subdirectory(tests)
    endif()
    if(METRONOME_BUILD_EXAMPLES)
        add_subdirectory(examples/bare_metal)
    endif()
endif()

# --- Install / package -----------------------------------------------------
include(CMakePackageConfigHelpers)

set(METRONOME_CMAKE_DIR "${CMAKE_INSTALL_DATADIR}/sensor_metronome/cmake")

install(TARGETS sensor_metronome EXPORT sensor_metronomeTargets)
install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(EXPORT sensor_metronomeTargets
    NAMESPACE sensor_metronome::
    DESTINATION "${METRONOME_CMAKE_DIR}")

configure_package_config_file(cmake/sensor_metronomeConfig.cmake.in
    "${PROJECT_BINARY_DIR}/sensor_metronomeConfig.cmake"
    INSTALL_DESTINATION "${METRONOME_CMAKE_DIR}")
write_basic_package_version_file("${PROJECT_BINARY_DIR}/sensor_metronomeConfigVersion.cmake"
    COMPATIBILITY SameMinorVersion
    ARCH_INDEPENDENT)
install(FILES
    "${PROJECT_BINARY_DIR}/sensor_metronomeConfig.cmake"
    "${PROJECT_BINARY_DIR}/sensor_metronomeConfigVersion.cmake"
    DESTINATION "${METRONOME_CMAKE_DIR}")
