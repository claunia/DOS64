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
# ANSI.SYS: the console takes ANSI escape sequences (D126). A driver, built with the SDK, with lib/ansi's parser.

cmake_minimum_required(VERSION 3.25)
project(ansi LANGUAGES C)

set(ansi_library "${CMAKE_CURRENT_SOURCE_DIR}/../../lib/ansi")

add_library(ansi MODULE ansi.c "${ansi_library}/src/parser.c")
target_include_directories(ansi PRIVATE "${ansi_library}/include" "${ansi_library}/../drvargs/include")
target_compile_options(ansi PRIVATE -Wall -Wextra -mgeneral-regs-only)
set_target_properties(ansi PROPERTIES OUTPUT_NAME ANSI SUFFIX ".SYS" C_STANDARD 17)