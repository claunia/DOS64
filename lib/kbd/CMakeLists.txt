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
# lib/kbd: keyboard scan codes and layouts.

add_library(dos64_kbd STATIC src/keyfile.c src/layout.c src/scancode.c)
target_include_directories(dos64_kbd PUBLIC include)
target_link_libraries(dos64_kbd PUBLIC dos64_base dos64_nls)

if(NOT DOS64_HOST)
    dos64_target_no_simd(dos64_kbd)
endif()

# DOS64's KEYBOARD.SYS, made from the FreeDOS layout sources: the target build puts it in \DOS64, and the unit tests
# read it.
find_program(DOS64_PYTHON NAMES python3 REQUIRED)
set(DOS64_KEYBOARD_SYS "${CMAKE_CURRENT_BINARY_DIR}/KEYBOARD.SYS" CACHE INTERNAL "")
file(GLOB layouts CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/third_party/keyb_lay/SOURCE/KEYB/LAYOUTS/*.KEY")
file(GLOB_RECURSE mappings CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/third_party/codepages/*")

add_custom_command(OUTPUT "${DOS64_KEYBOARD_SYS}"
    COMMAND "${DOS64_PYTHON}" "${PROJECT_SOURCE_DIR}/tools/nls/gen_keyboard.py" --output "${DOS64_KEYBOARD_SYS}"
            ${layouts}
    DEPENDS "${PROJECT_SOURCE_DIR}/tools/nls/gen_keyboard.py" ${layouts}
            "${PROJECT_SOURCE_DIR}/tools/nls/codepages.py" ${mappings}
    COMMENT "Generating KEYBOARD.SYS"
    VERBATIM)
add_custom_target(dos64_keyboard_sys DEPENDS "${DOS64_KEYBOARD_SYS}")

if(COMMAND dos64_stage_file)
    dos64_stage_file(FILE "${DOS64_KEYBOARD_SYS}" DESTINATION DOS64/KEYBOARD.SYS DEPENDS dos64_keyboard_sys)
endif()