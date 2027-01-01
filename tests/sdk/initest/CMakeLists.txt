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
# Builds INITEST.EXE and INIRTEST.EXE with the DOS64 SDK, as the runtime tests stage them.

cmake_minimum_required(VERSION 3.25)
project(initest LANGUAGES C CXX)

find_package(inih CONFIG REQUIRED)

add_executable(initest initest.c)
target_link_libraries(initest PRIVATE inih::inih)
set_target_properties(initest PROPERTIES OUTPUT_NAME INITEST SUFFIX ".EXE" C_STANDARD 17)

add_executable(inirtest inirtest.cpp)
target_link_libraries(inirtest PRIVATE inih::INIReader)
set_target_properties(inirtest PROPERTIES OUTPUT_NAME INIRTEST SUFFIX ".EXE" CXX_STANDARD 17)

foreach(program initest inirtest)
    target_compile_options(${program} PRIVATE -Wall -Wextra)
endforeach()