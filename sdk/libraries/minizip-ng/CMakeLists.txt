# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026-2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# minizip-ng 4.2.2, from third_party/minizip-ng, with DOS64's patches and DOS64's sources beside this file, built by its
# own CMake as "minizip", its name for the build that has zlib's old minizip API too, with its program, minizip.

cmake_minimum_required(VERSION 3.25)
project(dos64_minizip_ng LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/minizip-ng")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
file(GLOB DIRECTORIES RELATIVE "${SOURCE}" "${SOURCE}/*.c" "${SOURCE}/*.h" "${SOURCE}/*.cmakein")
list(APPEND DIRECTORIES CMakeLists.txt cmake compat)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB mz_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${mz_patches})

foreach(name mz_crypt_mbedtls mz_os_dos64 mz_strm_os_dos64)
    configure_file("${name}.c" "${DESTINATION}/${name}.c" COPYONLY)
endforeach()

# Nothing is fetched, so that PPMd, which it would build from 7-Zip's sources, is left out.
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(MZ_COMPAT ON)
set(MZ_ZLIB_FLAVOR zlib CACHE STRING "The SDK's zlib, and not zlib-ng, which is optional" FORCE)
set(MZ_BZIP2 ON)
set(MZ_ZSTD ON)
set(MZ_LZMA ON)
set(MZ_PPMD OFF)
set(MZ_PKCRYPT ON)
set(MZ_WZAES ON)
set(MZ_OPENSSL OFF)
set(MZ_FETCH_LIBS OFF)
# Its program, minizip, which its build makes with its tests.
set(MZ_BUILD_TESTS ON)
find_package(BZip2 REQUIRED)
find_package(LibLZMA REQUIRED)
find_package(zstd CONFIG REQUIRED)
add_subdirectory("${DESTINATION}" minizip-ng)