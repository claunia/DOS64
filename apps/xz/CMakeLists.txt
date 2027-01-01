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
# Builds XZ Utils 5.8.5's programs, XZ.EXE, XZDEC.EXE, LZMADEC.EXE and LZMAINFO.EXE, with the DOS64 SDK, from
# third_party/xz with DOS64's patches, by its own CMake, which builds their liblzma with them. xz's files and Ctrl-C
# are DOS64's sources here, in place of upstream's, which are POSIX's and Windows's.

cmake_minimum_required(VERSION 3.25)
project(dos64_xz LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/xz")
set(DIRECTORIES CMakeLists.txt cmake lib src)
# The programs' patches, and the library's, which the programs' copy of it takes too.
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(library_patches "${DOS64_ROOT}/sdk/libraries/liblzma/patches")
set(SUBDIRECTORY_PATCHES . "${library_patches}")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB xz_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch" "${library_patches}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${xz_patches})

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(BUILD_SHARED_LIBS OFF)
set(XZ_THREADS no CACHE STRING "No threads" FORCE)
set(XZ_SANDBOX no CACHE STRING "DOS64 has none" FORCE)
set(XZ_NLS OFF)
set(XZ_DOC OFF)
set(XZ_TOOL_SCRIPTS OFF)
add_subdirectory("${DESTINATION}" xz)

get_target_property(sources xz SOURCES)
list(FILTER sources EXCLUDE REGEX "src/xz/(file_io|signals)\\.c$")
set_property(TARGET xz PROPERTY SOURCES ${sources} "${CMAKE_CURRENT_SOURCE_DIR}/file_io_dos64.c"
             "${CMAKE_CURRENT_SOURCE_DIR}/signals_dos64.c")
# For private.h, which those include.
target_include_directories(xz PRIVATE "${DESTINATION}/src/xz")

foreach(program xz xzdec lzmadec lzmainfo)
    string(TOUPPER "${program}" name)
    set_target_properties(${program} PROPERTIES OUTPUT_NAME ${name} SUFFIX ".EXE"
                          RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endforeach()