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
# Builds HOLDTEST.EXE with the DOS64 SDK: holds a file open with a sharing mode and a locked range while a command
# runs (D264).

cmake_minimum_required(VERSION 3.25)
project(holdtest LANGUAGES C)

add_executable(holdtest holdtest.c)
target_compile_options(holdtest PRIVATE -Wall -Wextra)
set_target_properties(holdtest PROPERTIES OUTPUT_NAME HOLDTEST SUFFIX ".EXE" C_STANDARD 17)