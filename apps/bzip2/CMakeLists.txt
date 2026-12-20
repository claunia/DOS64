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
# Builds BZIP2.EXE with the DOS64 SDK: bzip2 1.0.8's program and library, from third_party/bzip2, with DOS64's patch.

cmake_minimum_required(VERSION 3.25)
project(bzip2 LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/bzip2")
set(DIRECTORIES blocksort.c bzip2.c bzlib.c bzlib.h bzlib_private.h compress.c crctable.c decompress.c huffman.c
                randtable.c)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/bzip2")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB bzip2_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${bzip2_patches})

set(sources blocksort bzip2 bzlib compress crctable decompress huffman randtable)
list(TRANSFORM sources PREPEND "${DESTINATION}/")
list(TRANSFORM sources APPEND ".c")

add_executable(bzip2 ${sources})
target_include_directories(bzip2 PRIVATE "${DESTINATION}")
target_compile_options(bzip2 PRIVATE -w)
set_target_properties(bzip2 PROPERTIES OUTPUT_NAME BZIP2 SUFFIX ".EXE" C_STANDARD 17)
