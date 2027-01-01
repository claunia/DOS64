# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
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
# Builds FLAC 1.5.0's programs, FLAC.EXE and METAFLAC.EXE, with the DOS64 SDK, from third_party/flac with DOS64's
# patches, by its own CMake, which builds their libFLAC with them.

cmake_minimum_required(VERSION 3.25)
project(dos64_flac LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/flac")
set(DIRECTORIES CMakeLists.txt config.cmake.h.in flac-config.cmake.in cmake include src)
# The programs' patches, and the library's, which the programs' copy of it takes too.
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(library_patches "${DOS64_ROOT}/sdk/libraries/flac/patches")
set(SUBDIRECTORY_PATCHES . "${library_patches}")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB flac_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch" "${library_patches}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${flac_patches})

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(BUILD_SHARED_LIBS OFF)
set(BUILD_CXXLIBS OFF)
set(BUILD_EXAMPLES OFF)
set(BUILD_TESTING OFF)
set(BUILD_DOCS OFF)
set(INSTALL_MANPAGES OFF)
add_subdirectory("${DESTINATION}" flac)

set_target_properties(flacapp PROPERTIES OUTPUT_NAME FLAC RUNTIME_OUTPUT_NAME FLAC SUFFIX ".EXE"
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set_target_properties(metaflac PROPERTIES OUTPUT_NAME METAFLAC SUFFIX ".EXE"
                      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")