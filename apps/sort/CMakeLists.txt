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
# Builds SORT.EXE with the DOS64 SDK.

cmake_minimum_required(VERSION 3.25)
project(sort LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(sort
    sort.c
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/nls.c"
    "${lib}/text/src/chars.c"
    "${lib}/text/src/sort.c")
target_include_directories(sort PRIVATE "${lib}/nls/include" "${lib}/text/include")
target_compile_options(sort PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
set_target_properties(sort PROPERTIES OUTPUT_NAME SORT SUFFIX ".EXE" C_STANDARD 17)