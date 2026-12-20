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
# Builds LOGIN.EXE with the DOS64 SDK, with lib/ansi's parser and screens for LOGIN.TXT and LOGIN.ERR.

cmake_minimum_required(VERSION 3.25)
project(login LANGUAGES C)

set(ansi_library "${CMAKE_CURRENT_SOURCE_DIR}/../../lib/ansi")

add_executable(login login.c "${ansi_library}/src/parser.c" "${ansi_library}/src/screen.c")
target_include_directories(login PRIVATE "${ansi_library}/include")
target_compile_options(login PRIVATE -Wall -Wextra)
set_target_properties(login PROPERTIES OUTPUT_NAME LOGIN SUFFIX ".EXE" C_STANDARD 17)