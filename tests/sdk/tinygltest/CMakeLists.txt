# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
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
# TINYGL.EXE, which draws on DOS64 with the SDK's TINYGL package.

cmake_minimum_required(VERSION 3.25)
project(tinygltest LANGUAGES C)

find_package(TinyGL CONFIG REQUIRED)

add_executable(tinygltest tinygltest.c)
target_compile_options(tinygltest PRIVATE -Wall -Wextra)
target_link_libraries(tinygltest PRIVATE TinyGL::TinyGL)
set_target_properties(tinygltest PROPERTIES OUTPUT_NAME TGLTEST SUFFIX ".EXE" C_STANDARD 17)