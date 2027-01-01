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
# Builds, with the DOS64 SDK, the programs that only giflib's tests use, from a copy of the release with DOS64's patches,
# as the runtime tests stage them. The others are part of the SDK's GIFLIB.

cmake_minimum_required(VERSION 3.25)
project(gifsuite LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
add_subdirectory("${DOS64_ROOT}/sdk/libraries/giflib" library EXCLUDE_FROM_ALL)

# The names that tests/programs/CMakeLists.txt lists.
set(tools gif2rgb gifecho giffilter gifsponge gifwedge)
set(common getarg.c qprintf.c)

set(SOURCE "${DOS64_ROOT}/third_party/giflib")
set(DIRECTORIES getarg.h ${common})

foreach(tool IN LISTS tools)
    list(APPEND DIRECTORIES ${tool}.c)
endforeach()

set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
file(GLOB gif_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${gif_patches})
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")

list(TRANSFORM common PREPEND "${DESTINATION}/")

foreach(tool IN LISTS tools)
    add_executable(${tool} "${DESTINATION}/${tool}.c" ${common})
    target_link_libraries(${tool} PRIVATE gif m)
    set_target_properties(${tool} PROPERTIES SUFFIX ".EXE" C_STANDARD 17)
endforeach()