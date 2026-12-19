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
# Builds UNFORMAT.EXE with the DOS64 SDK, and lib/mirror's image with it (D196).

cmake_minimum_required(VERSION 3.25)
project(unformat LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(unformat
    unformat.c
    scan.c
    scan_exfat.c
    "${lib}/base/src/crc32.c"
    "${lib}/base/src/string.c"
    "${lib}/mirror/src/mirror.c"
    "${lib}/mirror/src/volume.c")
target_include_directories(unformat PRIVATE "${lib}/base/include" "${lib}/fs/include" "${lib}/mirror/include"
                                            "${lib}/nls/include")
target_compile_options(unformat PRIVATE -Wall -Wextra)
set_target_properties(unformat PROPERTIES OUTPUT_NAME UNFORMAT SUFFIX ".EXE" C_STANDARD 17)