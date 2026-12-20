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
#
# Builds INSTALLHW.EXE with the DOS64 SDK, and with it lib/tui.

cmake_minimum_required(VERSION 3.25)
project(installhw LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(installhw
    config.c
    main.c
    "${lib}/hwmatch/src/catalog.c"
    "${lib}/hwmatch/src/dos64.c"
    "${lib}/hwmatch/src/hwids.c"
    "${lib}/base/src/string.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/console.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/dbcsfile.c"
    "${lib}/nls/src/nls.c"
    "${lib}/tui/backend/dos64.c"
    "${lib}/tui/src/dialog.c"
    "${lib}/tui/src/menu.c"
    "${lib}/tui/src/screen.c")
target_include_directories(installhw PRIVATE "${lib}/base/include" "${lib}/hwmatch/include" "${lib}/nls/include"
                                             "${lib}/tui/include" "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(installhw PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
set_target_properties(installhw PROPERTIES OUTPUT_NAME INSTALLHW SUFFIX ".EXE" C_STANDARD 17)