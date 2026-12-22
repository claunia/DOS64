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
# Builds Claunia's Rapid BASIC with the DOS64 SDK (D319, D328): RBASIC.EXE, from every part of this directory but the
# IDE, which comes later, with its program's entry and its DOS64 host, QBASIC.COM, which runs it (D318), and RBRT.EXE,
# the runtime of the programs it compiles: every part a program runs with, without the lines, the checker and the
# compiler, with its own entry (D331).

cmake_minimum_required(VERSION 3.25)
project(rbasic LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.c")
list(FILTER sources EXCLUDE REGEX "^${CMAKE_CURRENT_SOURCE_DIR}/dos64/(qbasic|rbrt)\\.c$")

# The IDE draws with lib/tui, as EDIT does.
add_executable(rbasic ${sources}
    "${lib}/base/src/string.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/console.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/nls.c"
    "${lib}/tui/backend/dos64.c"
    "${lib}/tui/src/dialog.c"
    "${lib}/tui/src/menu.c"
    "${lib}/tui/src/screen.c")
target_include_directories(rbasic PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${lib}/base/include" "${lib}/nls/include"
                                          "${lib}/tui/include")
target_compile_options(rbasic PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
set_target_properties(rbasic PROPERTIES OUTPUT_NAME RBASIC SUFFIX ".EXE" C_STANDARD 17)

add_executable(qbasic dos64/qbasic.c)
target_compile_options(qbasic PRIVATE -Wall -Wextra)
set_target_properties(qbasic PROPERTIES OUTPUT_NAME QBASIC SUFFIX ".COM" C_STANDARD 17)

set(runtime ${sources})
list(FILTER runtime EXCLUDE REGEX
     "^${CMAKE_CURRENT_SOURCE_DIR}/(main\\.c|ide/|edit/|help/|front/|check/|comp/(gen|x64|exe)\\.c)")
add_executable(rbrt ${runtime} dos64/rbrt.c)
target_include_directories(rbrt PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(rbrt PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
# Each procedure's slots are in its stack frame, as deep as QBasic's 2000 calls
target_link_options(rbrt PRIVATE -Wl,--stack,8388608)
set_target_properties(rbrt PROPERTIES OUTPUT_NAME RBRT SUFFIX ".EXE" C_STANDARD 17)