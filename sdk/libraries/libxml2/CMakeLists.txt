# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026-2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# libxml2 2.15.4's library, from third_party/libxml2, built by its own CMake, without its programs.

cmake_minimum_required(VERSION 3.25)
project(dos64_libxml2 LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/libxml2")
file(GLOB xml2_sources RELATIVE "${SOURCE}" "${SOURCE}/*.c" "${SOURCE}/*.h" "${SOURCE}/*.in")
set(DIRECTORIES CMakeLists.txt Copyright VERSION codegen include ${xml2_sources})
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB xml2_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${xml2_patches})

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(BUILD_SHARED_LIBS OFF)

# DOS64 has no iconv, so the encodings are those libxml2 knows itself, and no library is loaded while a program runs.
# There is no HTTP client in it by default, nor any longer an FTP one.
set(LIBXML2_WITH_ICONV OFF)
set(LIBXML2_WITH_ISO8859X ON)
set(LIBXML2_WITH_HTTP OFF)
set(LIBXML2_WITH_MODULES OFF)
set(LIBXML2_WITH_THREADS ON)
set(LIBXML2_WITH_ZLIB OFF)
set(LIBXML2_WITH_PROGRAMS ON)
set(LIBXML2_WITH_TESTS OFF)
add_subdirectory("${DESTINATION}" libxml2)