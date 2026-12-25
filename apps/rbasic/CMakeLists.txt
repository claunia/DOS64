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
# Builds Claunia's Rapid BASIC with the DOS64 SDK (D319, D328): RBASIC.EXE, from every part of this directory, with its
# IDE (D330), QBASIC.COM, which runs it (D318), and RBRT.OVL, the runtime of the programs it compiles: every part a
# program runs with, without the lines, the checker and the compiler, with its own entry (D331).
#
# What goes into a compiled program, the runtime and the code the compiler writes, is Apache-2.0 WITH LLVM-exception,
# as the SDK's runtime is, so a compiled program can be given away under any terms (D338): the configuration fails
# when one of those files says otherwise.

cmake_minimum_required(VERSION 3.25)
project(rbasic LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.c")
list(FILTER sources EXCLUDE REGEX "^${CMAKE_CURRENT_SOURCE_DIR}/dos64/(qbasic|rbrt)\\.c$")

# The IDE draws with lib/tui, as EDIT does.
add_executable(rbasic ${sources}
    "${lib}/base/src/string.c"
    "${lib}/fs/src/names.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/console.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/dbcsfile.c"
    "${lib}/nls/src/nls.c"
    "${lib}/shell/src/encoding.c"
    "${lib}/shell/src/listing.c"
    "${lib}/shell/src/listmade.c"
    "${lib}/shell/src/madealias.c"
    "${lib}/tui/backend/dos64.c"
    "${lib}/tui/src/dialog.c"
    "${lib}/tui/src/menu.c"
    "${lib}/tui/src/screen.c")
target_include_directories(rbasic PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${lib}/base/include" "${lib}/fs/include"
                                          "${lib}/nls/include" "${lib}/shell/include" "${lib}/tui/include")
target_compile_options(rbasic PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
set_target_properties(rbasic PROPERTIES OUTPUT_NAME RBASIC SUFFIX ".EXE" C_STANDARD 17)

add_executable(qbasic dos64/qbasic.c)
target_compile_options(qbasic PRIVATE -Wall -Wextra)
set_target_properties(qbasic PROPERTIES OUTPUT_NAME QBASIC SUFFIX ".COM" C_STANDARD 17)

set(runtime ${sources})
list(FILTER runtime EXCLUDE REGEX
     "^${CMAKE_CURRENT_SOURCE_DIR}/(main\\.c|ide/|edit/|help/|front/|check/|comp/(gen|x64|exe)\\.c)")
add_executable(rbrt ${runtime} dos64/rbrt.c)

file(GLOB runtime_licensed CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/comp/*.[ch]" "${CMAKE_CURRENT_SOURCE_DIR}/front/front.h"
     "${CMAKE_CURRENT_SOURCE_DIR}/front/keywords.h" "${CMAKE_CURRENT_SOURCE_DIR}/front/program.h")
foreach(dir IN ITEMS common runtime graphics screen io sound hw ir interp dos64)
    file(GLOB found CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/*.[ch]")
    list(APPEND runtime_licensed ${found})
endforeach()
list(FILTER runtime_licensed EXCLUDE REGEX "/dos64/qbasic\\.c$")
foreach(file IN LISTS runtime_licensed)
    file(STRINGS "${file}" spdx LIMIT_COUNT 1)
    if(NOT spdx STREQUAL "// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception")
        message(FATAL_ERROR "${file} goes into compiled programs and must be Apache-2.0 WITH LLVM-exception (D338)")
    endif()
endforeach()
target_include_directories(rbrt PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(rbrt PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
# Each procedure's slots are in its stack frame, as deep as QBasic's 2000 calls
target_link_options(rbrt PRIVATE -Wl,--stack,8388608)
set_target_properties(rbrt PROPERTIES OUTPUT_NAME RBRT SUFFIX ".OVL" C_STANDARD 17)