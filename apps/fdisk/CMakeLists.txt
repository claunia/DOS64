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
# Builds FDISK.EXE with the DOS64 SDK, and lib/part's sources with it.

cmake_minimum_required(VERSION 3.25)
project(fdisk LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(fdisk
    disk.c
    fdisk.c
    "${lib}/base/src/crc32.c"
    "${lib}/base/src/string.c"
    "${lib}/part/src/part.c"
    "${lib}/part/src/security.c"
    "${lib}/part/src/write.c")
target_include_directories(fdisk PRIVATE "${lib}/base/include" "${lib}/part/include" "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(fdisk PRIVATE -Wall -Wextra)
set_target_properties(fdisk PROPERTIES OUTPUT_NAME FDISK SUFFIX ".EXE" C_STANDARD 17)