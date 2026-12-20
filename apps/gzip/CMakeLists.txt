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
# Builds GZIP.EXE with the DOS64 SDK: GNU gzip 1.15, from third_party/gzip, with DOS64's patch, on DOS64's API
# (D111), and the few gnulib modules of the release it needs, configured by hand in config.h, as GNU make's port is.

cmake_minimum_required(VERSION 3.25)
project(gzip LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/gzip")
set(DIRECTORIES bits.c deflate.c deflate.h gzip.c gzip.h inflate.c lib lzw.h revision.h tailor.h trees.c unlzh.c
                unlzw.c unpack.c unzip.c util.c zip.c)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/gzip")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB gzip_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${gzip_patches} "${SOURCE}/UPSTREAM.md")

# The headers gnulib's configure makes from its templates, made the same way: getopt's, for getopt_long(), which the
# SDK's C library lacks, and version.h, as gzip's Makefile writes it.
set(GUARD_PREFIX GL)
set(HAVE_GETOPT_H 0)
set(HAVE_SYS_CDEFS_H 0)
set(INCLUDE_NEXT include_next)
set(NEXT_GETOPT_H "<getopt.h>")
set(PRAGMA_SYSTEM_HEADER "")
set(PRAGMA_COLUMNS "")
set(generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
configure_file("${DESTINATION}/lib/getopt.in.h" "${generated}/getopt.h" @ONLY)
configure_file("${DESTINATION}/lib/getopt-cdefs.in.h" "${generated}/getopt-cdefs.h" @ONLY)
file(WRITE "${generated}/version.h" "extern char const *Version;\n")

# gzip's sources, as its Makefile.am lists them, and the gnulib modules they call that DOS64's layer does not give.
set(sources bits deflate gzip inflate trees unlzh unlzw unpack unzip util zip)
list(TRANSFORM sources PREPEND "${DESTINATION}/")
set(gnulib basename-lgpl crc exitfail getopt getopt1 reallocarray xmalloc yesno)
list(TRANSFORM gnulib PREPEND "${DESTINATION}/lib/")
list(APPEND sources ${gnulib})
list(TRANSFORM sources APPEND ".c")

add_executable(gzip dos64.c ${sources})
target_include_directories(gzip PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${generated}" "${DESTINATION}/lib"
                                        "${DESTINATION}")
target_compile_definitions(gzip PRIVATE HAVE_CONFIG_H)
target_compile_options(gzip PRIVATE -w)
set_target_properties(gzip PROPERTIES OUTPUT_NAME GZIP SUFFIX ".EXE" C_STANDARD 23)