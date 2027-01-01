# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026-2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Expat 2.11.0's library, from third_party/expat, built by its own CMake, without its program.

cmake_minimum_required(VERSION 3.25)
project(dos64_expat LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/expat/expat")
set(DIRECTORIES CMakeLists.txt ConfigureChecks.cmake cmake expat.pc.cmake expat_config.h.cmake gennmtab lib xmlwf)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB expat_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${expat_patches})

# In <stdio.h>, where <sys/types.h>, which DOS64 does not have, is looked for.
set(HAVE_OFF_T ON)
set(EXPAT_SHARED_LIBS OFF)
set(EXPAT_BUILD_TOOLS ON)
set(EXPAT_BUILD_EXAMPLES OFF)
set(EXPAT_BUILD_TESTS OFF)
set(EXPAT_BUILD_DOCS OFF)
add_subdirectory("${DESTINATION}" expat)