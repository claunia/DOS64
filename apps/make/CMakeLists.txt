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
# Builds MAKE.EXE, GNU make, with the DOS64 SDK: the release in third_party/make with DOS64's patches and its DOS64
# layer (D117).

cmake_minimum_required(VERSION 3.25)
project(make LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/make")
set(DIRECTORIES src)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/gnu-make")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB make_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${make_patches} "${SOURCE}/UPSTREAM.md")

# GNU make's own sources, as its Basic.mk lists them, with DOS64's layer in place of posixos.c.
set(sources ar arscan commands default dir expand file function getopt getopt1 guile hash implicit job load loadapi
            main misc output read remake rule shuffle signame strcache variable version vpath remote-stub)
list(TRANSFORM sources PREPEND "${DESTINATION}/src/")
list(TRANSFORM sources APPEND ".c")

add_executable(make dos64.c ${sources})
target_include_directories(make PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${DESTINATION}/src")
target_compile_definitions(make PRIVATE HAVE_CONFIG_H)
set_target_properties(make PROPERTIES OUTPUT_NAME MAKE SUFFIX ".EXE" C_STANDARD 17)