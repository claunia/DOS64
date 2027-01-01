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
# Builds libpng's own test programs with the DOS64 SDK, from the submodule, as the runtime tests stage them.

cmake_minimum_required(VERSION 3.25)
project(pngsuite LANGUAGES C)

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../sdk/libraries/libpng" library EXCLUDE_FROM_ALL)
get_filename_component(source "${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/libpng" ABSOLUTE)

# pngvalid and pngstest are built from copies, with DOS64's patches.
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
set(DIRECTORIES contrib)
set(SOURCE "${source}")
file(GLOB png_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${png_patches})
include("${CMAKE_CURRENT_SOURCE_DIR}/../../../cmake/PrepareImportedSource.cmake")
set(copy "${DESTINATION}")

# The names that tests/programs/CMakeLists.txt lists.
set(pngtest_source "${source}/pngtest.c")
set(pnggetset_source "${source}/contrib/libtests/pnggetset.c")
set(pngvalid_source "${copy}/contrib/libtests/pngvalid.c")
set(pngstest_source "${copy}/contrib/libtests/pngstest.c")
set(pngunknown_source "${source}/contrib/libtests/pngunknown.c")
set(pngimage_source "${source}/contrib/libtests/pngimage.c")

foreach(test pngtest pnggetset pngvalid pngstest pngunknown pngimage)
    add_executable(${test} "${${test}_source}")
    target_include_directories(${test} PRIVATE "${source}" "${source}/contrib/libtests" "${CMAKE_CURRENT_BINARY_DIR}/library/include")
    target_link_libraries(${test} PRIVATE png_static)
    set_target_properties(${test} PROPERTIES SUFFIX ".EXE" C_STANDARD 17)
endforeach()