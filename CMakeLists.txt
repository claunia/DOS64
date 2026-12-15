# SPDX-License-Identifier: GPL-3.0-or-later
#
# DOS64 top-level build.
#
# The same source tree is configured in one of two modes:
#  - Target mode (default): cross-compiles the loader, kernel, drivers and programs with cmake/toolchain-uefi.cmake.
#  - Host mode (DOS64_HOST=ON): builds the portable libraries, the host tools and the unit tests with the host compiler.
# Use the presets in CMakePresets.json instead of configuring by hand.

cmake_minimum_required(VERSION 3.25)

project(DOS64 VERSION 0.1.0 DESCRIPTION "64-bit DOS for UEFI machines" LANGUAGES C)

option(DOS64_HOST "Build the host tools and unit tests instead of the DOS64 target" OFF)
option(DOS64_BUILD_TESTS "Build the unit tests (host mode only)" ON)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

if(DOS64_HOST)
    add_subdirectory(lib)
    add_subdirectory(tools)

    if(DOS64_BUILD_TESTS)
        enable_language(CXX)
        enable_testing()
        add_subdirectory(tests)
    endif()
else()
    if(NOT CMAKE_CROSSCOMPILING)
        message(FATAL_ERROR "Target builds need cmake/toolchain-uefi.cmake. Configure with a uefi-* preset, "
                            "or with -DDOS64_HOST=ON for the host tools and tests.")
    endif()

    include(Dos64)

    add_subdirectory(lib)
    add_subdirectory(boot)
    add_subdirectory(kernel)
    add_subdirectory(drivers)
    add_subdirectory(apps)
    add_subdirectory(sdk)
    add_subdirectory(dosbox)
    add_subdirectory(net)
endif()