# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026-2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# zlib-ng 2.3.3, from third_party/zlib-ng, with DOS64's patches, built by its own CMake with its own API, whose names begin
# with zng_, so that it is beside the SDK's zlib: with zlib's names, its headers and library would be zlib's too.

cmake_minimum_required(VERSION 3.25)
project(dos64_zlib_ng LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/zlib-ng")
file(GLOB DIRECTORIES RELATIVE "${SOURCE}" "${SOURCE}/*.c" "${SOURCE}/*.h" "${SOURCE}/*.in" "${SOURCE}/*.cmakein"
     "${SOURCE}/*.empty")
list(APPEND DIRECTORIES CMakeLists.txt arch cmake test)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB zng_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${zng_patches})

# What the processor has, up to AVX-512, is asked for when the program runs.
set(ZLIB_COMPAT OFF)
set(WITH_GZFILEOP ON)
set(WITH_RUNTIME_CPU_DETECTION ON)
set(BUILD_TESTING OFF)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
add_subdirectory("${DESTINATION}" zlib-ng)

# Its programs, minigzip and minideflate, which its own build makes only with all of its tests.
foreach(program MINIGZIP MINIDEFLATE)
    string(TOLOWER "${program}" lower)
    add_executable(${lower} "${DESTINATION}/test/${lower}.c")
    target_include_directories(${lower} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/zlib-ng" "${DESTINATION}")
    target_link_libraries(${lower} PRIVATE zlib-ng)
    set_target_properties(${lower} PROPERTIES OUTPUT_NAME ${program} SUFFIX ".EXE" C_STANDARD 17)
    install(TARGETS ${lower} RUNTIME DESTINATION bin)
endforeach()