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
# SDL2NET.EXE, which talks TCP and UDP on DOS64 with the SDK's SDL2 and SDL2_NET packages.

cmake_minimum_required(VERSION 3.25)
project(sdl2nettest LANGUAGES C)

find_package(SDL2 CONFIG REQUIRED)
find_package(SDL2_net CONFIG REQUIRED)

add_executable(sdl2nettest sdl2nettest.c)
target_compile_options(sdl2nettest PRIVATE -Wall -Wextra)
target_link_libraries(sdl2nettest PRIVATE SDL2_net::SDL2_net SDL2::SDL2)
set_target_properties(sdl2nettest PROPERTIES OUTPUT_NAME SDL2NET SUFFIX ".EXE" C_STANDARD 17)