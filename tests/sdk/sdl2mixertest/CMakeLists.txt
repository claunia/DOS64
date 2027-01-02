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
# SDL2MIX.EXE, which decodes and plays sounds on DOS64 with the SDK's SDL2 and SDL2_MIXER packages.

cmake_minimum_required(VERSION 3.25)
project(sdl2mixertest LANGUAGES C CXX)

find_package(SDL2 CONFIG REQUIRED)
find_package(SDL2_mixer CONFIG REQUIRED)

add_executable(sdl2mixertest sdl2mixertest.c)
target_compile_options(sdl2mixertest PRIVATE -Wall -Wextra)
target_link_libraries(sdl2mixertest PRIVATE SDL2_mixer::SDL2_mixer SDL2::SDL2)
# FluidSynth, which is written in C++, is linked with C++'s driver.
set_target_properties(sdl2mixertest PROPERTIES OUTPUT_NAME SDL2MIX SUFFIX ".EXE" C_STANDARD 17 LINKER_LANGUAGE CXX)