# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# DOS64 top-level build.
#
# The same source tree is configured in one of two modes:
#  - Target mode (default): cross-compiles the loader, kernel, drivers and programs with cmake/toolchain-uefi.cmake and
#    DOS64's own clang and lld, which cmake/Dos64Toolchain.cmake makes first, in build/toolchain.
#  - Host mode (DOS64_HOST=ON): builds the portable libraries, the host tools and the unit tests with the host compiler.
# Use the presets in CMakePresets.json instead of configuring by hand.

cmake_minimum_required(VERSION 3.25)

# The compiler must be there before project() looks for it. A toolchain made in another tree, given as
# DOS64_TOOLCHAIN_DIR, as a worktree takes the main checkout's, is used as it is: made again from this tree's sources,
# it would change under the other tree's builds, and that tree's would make it again.
if(NOT DOS64_HOST)
    get_filename_component(dos64_own_toolchain "${CMAKE_CURRENT_SOURCE_DIR}/build/toolchain" ABSOLUTE)
    set(dos64_borrowed_toolchain "")

    if(DOS64_TOOLCHAIN_DIR)
        get_filename_component(dos64_borrowed_toolchain "${DOS64_TOOLCHAIN_DIR}" ABSOLUTE)
    endif()

    if(dos64_borrowed_toolchain AND NOT dos64_borrowed_toolchain STREQUAL dos64_own_toolchain AND
       EXISTS "${dos64_borrowed_toolchain}/bin/clang" AND EXISTS "${dos64_borrowed_toolchain}/bin/ld.lld")
        message(STATUS "DOS64's clang and lld from ${dos64_borrowed_toolchain}, used as they are: they are not made "
                       "again from this tree's sources")
        set(DOS64_TOOLCHAIN_DIR "${dos64_borrowed_toolchain}" CACHE PATH
            "DOS64's clang and lld for the host, which every build directory shares" FORCE)
    else()
        include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Dos64Toolchain.cmake")
    endif()
endif()

project(DOS64 VERSION 0.1.0 DESCRIPTION "64-bit DOS for UEFI machines" LANGUAGES C)

option(DOS64_HOST "Build the host tools and unit tests instead of the DOS64 target" OFF)
option(DOS64_BUILD_TESTS "Build the unit tests (host mode only)" ON)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(Dos64Ccache)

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
    include(Dos64HostTools)
    include(Dos64Images)
    include(Dos64Packages)
    include(Dos64Help)
    include(Dos64Docs)

    # The paths in the debugging information and in __FILE__ are relative to the source tree, as apps/fc/fc.c, never
    # naming the computer and the folder that built them (D379).
    add_compile_options("-ffile-prefix-map=${PROJECT_SOURCE_DIR}/=")

    add_subdirectory(lib)
    add_subdirectory(boot)
    add_subdirectory(kernel)
    add_subdirectory(drivers)
    add_subdirectory(sdk)
    add_subdirectory(apps)
    add_subdirectory(dosbox)
    add_subdirectory(net)
    add_subdirectory(drivers/audio)
    add_subdirectory(drivers/bluetooth)
    add_subdirectory(drivers/fs)
    add_subdirectory(drivers/serial)
    add_subdirectory(demos)
    add_subdirectory(docs)

    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        set(DOS64_TEST_PROGRAMS_DEFAULT ON)
    else()
        set(DOS64_TEST_PROGRAMS_DEFAULT OFF)
    endif()

    option(DOS64_TEST_PROGRAMS "Build the runtime test programs and put them in \\TESTS on the images"
           ${DOS64_TEST_PROGRAMS_DEFAULT})

    if(DOS64_TEST_PROGRAMS)
        add_subdirectory(tests/programs)
        add_subdirectory(tests/programs16)
        add_subdirectory(tests/lemu/shell)
    endif()

    # Every program and driver built with the SDK, with the SDK's own tools for DOS64 and its samples.
    get_property(dos64_programs GLOBAL PROPERTY DOS64_PROGRAM_TARGETS)
    add_custom_target(programs DEPENDS ${dos64_programs})

    dos64_add_help_file()
    dos64_stage_package_keys()
    dos64_add_packages_target()
endif()