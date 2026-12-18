# SPDX-License-Identifier: MIT
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the MIT license, as libuv is; see third_party/cmake/Utilities/cmlibuv/LICENSE.
#
# Included by the projects built with the SDK that use libuv, CMake's and UVTEST's: makes libuv_dos64, a static
# library of the libuv CMake bundles, with DOS64's patches, the parts of it all platforms share, and DOS64's layer in
# place of its Unix and Windows ones (D120). DOS64_ROOT is the repository.
#
# CMake's own build, whose source has the patches already, sets LIBUV_DOS64_SOURCE to it and LIBUV_DOS64_TARGET to the
# name it wants for the library.

set(libuv_dos64 "${CMAKE_CURRENT_LIST_DIR}")

if(NOT DEFINED LIBUV_DOS64_TARGET)
    set(LIBUV_DOS64_TARGET libuv_dos64)
endif()

if(DEFINED LIBUV_DOS64_SOURCE)
    set(DESTINATION "${LIBUV_DOS64_SOURCE}")
else()
    set(SOURCE "${DOS64_ROOT}/third_party/cmake/Utilities/cmlibuv")
    set(DIRECTORIES include src)
    set(PATCHES "${libuv_dos64}/patches")
    set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/cmlibuv")
    include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
    file(GLOB libuv_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${libuv_patches})
endif()

add_library(${LIBUV_DOS64_TARGET} STATIC
    "${DESTINATION}/src/strscpy.c"
    "${DESTINATION}/src/strtok.c"
    "${DESTINATION}/src/timer.c"
    "${DESTINATION}/src/uv-common.c"
    "${DESTINATION}/src/uv-data-getter-setters.c"
    "${DESTINATION}/src/version.c"
    "${libuv_dos64}/src/core.c"
    "${libuv_dos64}/src/fs.c"
    "${libuv_dos64}/src/process.c"
    "${libuv_dos64}/src/stream.c")

# DOS64's platform header comes before libuv's own headers, beside which uv.h looks for it.
target_include_directories(${LIBUV_DOS64_TARGET} PUBLIC "${libuv_dos64}/include" "${DESTINATION}/include")
target_include_directories(${LIBUV_DOS64_TARGET} PRIVATE "${DESTINATION}/src")
set_target_properties(${LIBUV_DOS64_TARGET} PROPERTIES C_STANDARD 11)