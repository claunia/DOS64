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
# Builds NET.EXE with the DOS64 SDK, and lib/tui with it for NET SCAN's dialog.

cmake_minimum_required(VERSION 3.25)
project(net LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(net
    net.c
    netcfg.c
    netname.c
    wifi.c
    wifi_cmd.c
    wifi_ui.c
    "${lib}/base/src/string.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/console.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/dbcsfile.c"
    "${lib}/nls/src/nls.c"
    "${lib}/tui/backend/dos64.c"
    "${lib}/tui/src/dialog.c"
    "${lib}/tui/src/menu.c"
    "${lib}/tui/src/screen.c"
    "${lib}/wificfg/src/edit.c"
    "${lib}/wificfg/src/line.c")
target_include_directories(net PRIVATE "${lib}/base/include" "${lib}/nls/include" "${lib}/smb/include"
                                       "${lib}/tui/include" "${lib}/wificfg/include"
                                       "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(net PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
set_target_properties(net PROPERTIES OUTPUT_NAME NET SUFFIX ".EXE" C_STANDARD 17)