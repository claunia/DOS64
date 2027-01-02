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
# SDL3TTF.EXE, which draws text on DOS64 with the SDK's SDL3 and SDL3_TTF packages.

cmake_minimum_required(VERSION 3.25)
project(sdl3ttftest LANGUAGES C CXX)

find_package(SDL3 CONFIG REQUIRED)
find_package(SDL3_ttf CONFIG REQUIRED)

add_executable(sdl3ttftest sdl3ttftest.c)
target_compile_options(sdl3ttftest PRIVATE -Wall -Wextra)
target_link_libraries(sdl3ttftest PRIVATE SDL3_ttf::SDL3_ttf SDL3::SDL3)
# HarfBuzz, which is written in C++, is linked with C++'s driver.
set_target_properties(sdl3ttftest PROPERTIES OUTPUT_NAME SDL3TTF SUFFIX ".EXE" C_STANDARD 17 LINKER_LANGUAGE CXX)