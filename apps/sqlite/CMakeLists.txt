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
# Builds SQLITE3.EXE with the DOS64 SDK: SQLite's shell, from third_party/sqlite, with DOS64's patch, linked with the
# SDK's SQLite library.

cmake_minimum_required(VERSION 3.25)
project(sqlite3shell LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

find_package(SQLite3 CONFIG REQUIRED)

set(SOURCE "${DOS64_ROOT}/third_party/sqlite")
set(DIRECTORIES shell.c)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/sqlite")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB sqlite_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${sqlite_patches})

add_executable(sqlite3shell "${DESTINATION}/shell.c")
# The options the library is built with that the shell needs to know; there is no program to run .system with.
target_compile_definitions(sqlite3shell PRIVATE SQLITE_NOHAVE_SYSTEM SQLITE_OMIT_LOAD_EXTENSION SQLITE_THREADSAFE=1)
target_compile_options(sqlite3shell PRIVATE -w)
target_link_libraries(sqlite3shell PRIVATE SQLite::sqlite3)
set_target_properties(sqlite3shell PROPERTIES OUTPUT_NAME SQLITE3 SUFFIX ".EXE" C_STANDARD 17)