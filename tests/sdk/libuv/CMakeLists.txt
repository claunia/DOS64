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
# Builds UVTEST.EXE with the DOS64 SDK, with libuv as CMake bundles it and DOS64's layer of it, as the runtime tests
# stage it.

cmake_minimum_required(VERSION 3.25)
project(uvtest LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
include("${DOS64_ROOT}/apps/cmake/libuv/libuv.cmake")

add_executable(uvtest uvtest.c)
target_link_libraries(uvtest PRIVATE libuv_dos64)
set_target_properties(uvtest PROPERTIES OUTPUT_NAME UVTEST SUFFIX ".EXE" C_STANDARD 11)