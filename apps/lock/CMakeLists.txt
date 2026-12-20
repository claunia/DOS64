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
# Builds LOCK.EXE with the DOS64 SDK, with lib/ansi's parser for its screens, LOCK.TXT and LOCK.ERR.

cmake_minimum_required(VERSION 3.25)
project(lock LANGUAGES C)

set(ansi_library "${CMAKE_CURRENT_SOURCE_DIR}/../../lib/ansi")

add_executable(lock lock.c "${ansi_library}/src/parser.c" "${ansi_library}/src/screen.c")
target_include_directories(lock PRIVATE "${ansi_library}/include")
target_compile_options(lock PRIVATE -Wall -Wextra)
set_target_properties(lock PROPERTIES OUTPUT_NAME LOCK SUFFIX ".EXE" C_STANDARD 17)