# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# liblzma: XZ Utils 5.8.5's library, from third_party/xz, with DOS64's patch, built by its own CMake, without threads,
# which it uses through POSIX's or Windows's, and without XZ Utils' programs.

cmake_minimum_required(VERSION 3.25)
project(dos64_liblzma LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/xz")
set(DIRECTORIES CMakeLists.txt cmake lib src)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB xz_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${xz_patches})

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(XZ_THREADS no CACHE STRING "No threads" FORCE)
set(XZ_SANDBOX no CACHE STRING "Only the programs have one" FORCE)
set(XZ_NLS OFF)
set(XZ_DOC OFF)

foreach(tool XZ XZDEC LZMADEC LZMAINFO SCRIPTS)
    set(XZ_TOOL_${tool} OFF)
endforeach()

add_subdirectory("${DESTINATION}" xz)

# getopt_long() for the programs, under the LGPL, which nothing here uses.
if(TARGET libgnu)
    set_target_properties(libgnu PROPERTIES EXCLUDE_FROM_ALL ON)
endif()