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
# Builds SPEEDTST.EXE with the DOS64 SDK: SQLite's speedtest1, from third_party/sqlite, whose --verify checks its
# results, as the runtime tests stage it.

cmake_minimum_required(VERSION 3.25)
project(speedtest1 LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

find_package(SQLite3 CONFIG REQUIRED)

set(SOURCE "${DOS64_ROOT}/third_party/sqlite")
set(DIRECTORIES test/speedtest1.c)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/sqlite")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB speedtest_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${speedtest_patches})

add_executable(speedtest1 "${DESTINATION}/speedtest1.c")
target_compile_options(speedtest1 PRIVATE -w)
target_link_libraries(speedtest1 PRIVATE SQLite::sqlite3)
set_target_properties(speedtest1 PROPERTIES OUTPUT_NAME SPEEDTST SUFFIX ".EXE" C_STANDARD 17)