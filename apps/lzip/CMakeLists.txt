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
# Builds LZIP.EXE with the DOS64 SDK: lzip 1.26, from third_party/lzip, with DOS64's patch, on DOS64's
# API (D111).

cmake_minimum_required(VERSION 3.25)
project(lzip LANGUAGES C CXX)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/lzip")
set(DIRECTORIES arg_parser.cc arg_parser.h decoder.cc decoder.h encoder_base.cc encoder_base.h encoder.cc encoder.h
                fast_encoder.cc fast_encoder.h list.cc lzip.h lzip_index.cc lzip_index.h main.cc)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/lzip")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB lzip_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${lzip_patches} "${SOURCE}/UPSTREAM.md")

set(sources arg_parser decoder encoder_base encoder fast_encoder list lzip_index main)
list(TRANSFORM sources PREPEND "${DESTINATION}/")
list(TRANSFORM sources APPEND ".cc")

add_executable(lzip main.c ${sources})
target_include_directories(lzip PRIVATE "${DESTINATION}")
# As lzip's own Makefile builds it.
target_compile_definitions(lzip PRIVATE PROGVERSION="1.26")
target_compile_options(lzip PRIVATE -w)
set_target_properties(lzip PROPERTIES OUTPUT_NAME LZIP SUFFIX ".EXE" C_STANDARD 17 CXX_STANDARD 17)