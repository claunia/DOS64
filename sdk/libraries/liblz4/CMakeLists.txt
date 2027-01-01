# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026-2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# liblz4: LZ4 1.12.0's library, from third_party/lz4, built by its own CMake, without worker threads, which it runs on
# POSIX's or Windows's, and without LZ4's program, whose license is the GPL.

cmake_minimum_required(VERSION 3.25)
project(dos64_liblz4 LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

# "build", "lib" and "programs" keep their places, as the build finds the library's sources from its own.
set(SOURCE "${DOS64_ROOT}/third_party/lz4")
set(DIRECTORIES build lib programs)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB lz4_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${lz4_patches})

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(LZ4_BUNDLED_MODE OFF)
set(LZ4_BUILD_CLI ON)
set(LZ4_BUILD_MULTITHREAD OFF)
set(LZ4_STATIC_MULTITHREAD OFF)

# What it checks to leave CPack out, whose files are not copied.
set(CPack_CMake_INCLUDED ON)
add_subdirectory("${DESTINATION}/build/cmake" lz4)

# unlz4 and lz4cat, which upstream links to lz4 on Unix, are copies that tell themselves apart by their names (D256).
foreach(name unlz4 lz4cat)
    install(FILES "$<TARGET_FILE:lz4cli>" DESTINATION bin RENAME ${name}.exe)
endforeach()