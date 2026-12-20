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
# Builds ZSTD.EXE with the DOS64 SDK: zstd's own program and its library, from third_party/zstd, with DOS64's patch, on
# DOS64's API (D111).

cmake_minimum_required(VERSION 3.25)
project(zstd LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/zstd")
set(DIRECTORIES lib programs)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/zstd")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB zstd_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${zstd_patches})

file(GLOB library_sources "${DESTINATION}/lib/common/*.c" "${DESTINATION}/lib/compress/*.c"
     "${DESTINATION}/lib/decompress/*.c" "${DESTINATION}/lib/dictBuilder/*.c")
set(program_sources benchfn benchzstd datagen dibio fileio fileio_asyncio lorem timefn util zstdcli zstdcli_trace)
list(TRANSFORM program_sources PREPEND "${DESTINATION}/programs/")
list(TRANSFORM program_sources APPEND ".c")

add_executable(zstd main.c ${program_sources} ${library_sources})
target_include_directories(zstd PRIVATE "${DESTINATION}/lib" "${DESTINATION}/lib/common" "${DESTINATION}/programs")
# One thread, no assembly, no formats before v0.8 and no tracing: what the SDK's own zstd is built with.
target_compile_definitions(zstd PRIVATE ZSTD_DISABLE_ASM ZSTD_LEGACY_SUPPORT=0 ZSTD_TRACE=0)
target_compile_options(zstd PRIVATE -w)
set_target_properties(zstd PROPERTIES OUTPUT_NAME ZSTD SUFFIX ".EXE" C_STANDARD 17)