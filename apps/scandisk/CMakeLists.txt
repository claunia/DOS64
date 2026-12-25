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
# Builds SCANDISK.EXE with the DOS64 SDK, and with it lib/fs's volume check and lib/tui; names the code page does not
# spell are shown by their aliases, with lib/shell's listings, as DIR shows them.

cmake_minimum_required(VERSION 3.25)
project(scandisk LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(scandisk
    ini.c
    scandisk.c
    screen.c
    "${lib}/base/src/string.c"
    "${lib}/fs/src/check.c"
    "${lib}/fs/src/names.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/console.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/dbcsfile.c"
    "${lib}/nls/src/nls.c"
    "${lib}/shell/src/encoding.c"
    "${lib}/shell/src/listing.c"
    "${lib}/tui/backend/dos64.c"
    "${lib}/tui/src/dialog.c"
    "${lib}/tui/src/menu.c"
    "${lib}/tui/src/screen.c")
target_include_directories(scandisk PRIVATE "${lib}/base/include" "${lib}/fs/include" "${lib}/nls/include"
                                            "${lib}/shell/include" "${lib}/tui/include" "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(scandisk PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
set_target_properties(scandisk PROPERTIES OUTPUT_NAME SCANDISK SUFFIX ".EXE" C_STANDARD 17)