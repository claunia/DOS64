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
# Builds UNDELETE.EXE with the DOS64 SDK, and lib/undelete's files with it (D198).

cmake_minimum_required(VERSION 3.25)
project(undelete LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(undelete
    disk.c
    undelete.c
    "${lib}/base/src/crc32.c"
    "${lib}/base/src/string.c"
    "${lib}/fs/src/names.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/dbcsfile.c"
    "${lib}/nls/src/nls.c"
    "${lib}/shell/src/encoding.c"
    "${lib}/shell/src/listing.c"
    "${lib}/shell/src/listmade.c"
    "${lib}/shell/src/madealias.c"
    "${lib}/undelete/src/undelete.c")
target_include_directories(undelete PRIVATE "${lib}/base/include" "${lib}/fs/include" "${lib}/nls/include"
                                            "${lib}/shell/include" "${lib}/undelete/include")
target_compile_options(undelete PRIVATE -Wall -Wextra)
set_target_properties(undelete PROPERTIES OUTPUT_NAME UNDELETE SUFFIX ".EXE" C_STANDARD 17)