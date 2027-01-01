# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026-2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# PCRE2 10.50's 8-bit and 32-bit libraries, from third_party/pcre2, built by its own CMake with the just-in-time compiler,
# and its programs, pcre2grep and pcre2test. Its wrapper with POSIX's functions is not installed.

cmake_minimum_required(VERSION 3.25)
project(dos64_pcre2 LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/pcre2")
set(DIRECTORIES CMakeLists.txt cmake deps src libpcre2-8.pc.in libpcre2-32.pc.in libpcre2-posix.pc.in pcre2-config.in)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")

if(NOT EXISTS "${SOURCE}/deps/sljit/sljit_src/sljitLir.c")
    message(FATAL_ERROR "PCRE2 needs its own submodule: git submodule update --init --recursive third_party/pcre2")
endif()

include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB pcre2_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${pcre2_patches})

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)

# A wchar_t has 32 bits, as on Unix, and nothing of DOS64's has 16.
set(PCRE2_BUILD_PCRE2_8 ON)
set(PCRE2_BUILD_PCRE2_16 OFF)
set(PCRE2_BUILD_PCRE2_32 ON)
set(PCRE2_SUPPORT_JIT ON)
# Its programs, pcre2grep and pcre2test, which its build makes with its tests. DOS64 has no fork() for the callouts that
# run programs, and they read no compressed files.
set(PCRE2_BUILD_PCRE2GREP ON)
set(PCRE2_BUILD_TESTS ON)
set(PCRE2GREP_SUPPORT_CALLOUT_FORK OFF)
set(PCRE2_SUPPORT_LIBZ OFF)
set(PCRE2_SUPPORT_LIBBZ2 OFF)
add_subdirectory("${DESTINATION}" pcre2)