# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026-2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Brotli 1.2.1's three libraries, from third_party/brotli, built by its own CMake, without its program.

cmake_minimum_required(VERSION 3.25)
project(dos64_brotli LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/brotli")
set(DIRECTORIES CMakeLists.txt c scripts)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB brotli_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${brotli_patches})

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(BUILD_SHARED_LIBS OFF)
set(BROTLI_BUNDLED_MODE OFF)
set(BROTLI_BUILD_TOOLS ON CACHE BOOL "" FORCE)
set(BROTLI_DISABLE_TESTS ON)

# Without it the encoder ends the program when there is no memory left, instead of returning that it failed.
add_compile_definitions(BROTLI_ENCODER_CLEANUP_ON_OOM)
add_subdirectory("${DESTINATION}" brotli)

# Brotli has no CMake package of its own.
include(CMakePackageConfigHelpers)
write_basic_package_version_file(brotli-config-version.cmake VERSION 1.2.1 COMPATIBILITY SameMajorVersion)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/brotli-config.cmake"
     "include(\"\${CMAKE_CURRENT_LIST_DIR}/brotli-targets.cmake\")\n")
install(EXPORT brotli-targets NAMESPACE brotli:: DESTINATION lib/cmake/brotli)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/brotli-config.cmake"
              "${CMAKE_CURRENT_BINARY_DIR}/brotli-config-version.cmake" DESTINATION lib/cmake/brotli)