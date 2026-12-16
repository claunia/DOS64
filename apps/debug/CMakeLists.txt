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
# Builds DEBUG.EXE with the DOS64 SDK, and with it lib/x86's decoder and assembler.

cmake_minimum_required(VERSION 3.25)
project(debug LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(debug
    debug.c
    "${lib}/x86/src/apx.c"
    "${lib}/x86/src/assemble.c"
    "${lib}/x86/src/decode.c"
    "${lib}/x86/src/tables.c"
    "${lib}/x86/src/vex.c")
target_include_directories(debug PRIVATE "${lib}/x86/include")
target_compile_options(debug PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
set_target_properties(debug PROPERTIES OUTPUT_NAME DEBUG SUFFIX ".EXE" C_STANDARD 17)