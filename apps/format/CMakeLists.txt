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
# Builds FORMAT.EXE with the DOS64 SDK, and lib/fs's formatters, lib/floppy's formats and
# lib/mirror's unformat image with it.

cmake_minimum_required(VERSION 3.25)
project(format LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(format
    format.c
    xdfvolume.c
    "${lib}/base/src/crc32.c"
    "${lib}/base/src/string.c"
    "${lib}/floppy/src/floppy.c"
    "${lib}/floppy/src/xdf.c"
    "${lib}/fs/src/aliases.c"
    "${lib}/fs/src/exfat.c"
    "${lib}/fs/src/exfat_format.c"
    "${lib}/fs/src/exfat_upcase.c"
    "${lib}/fs/src/fat.c"
    "${lib}/fs/src/fat_format.c"
    "${lib}/fs/src/format_common.c"
    "${lib}/fs/src/fs.c"
    "${lib}/fs/src/names.c"
    "${lib}/fs/src/path.c"
    "${lib}/mirror/src/mirror.c"
    "${lib}/mirror/src/volume.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/dbcsfile.c"
    "${lib}/nls/src/nls.c")
target_include_directories(format PRIVATE "${lib}/base/include" "${lib}/floppy/include" "${lib}/fs/include"
                                          "${lib}/mirror/include" "${lib}/nls/include")
target_compile_options(format PRIVATE -Wall -Wextra)
set_target_properties(format PROPERTIES OUTPUT_NAME FORMAT SUFFIX ".EXE" C_STANDARD 17)