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
# Builds SDL2TEST.EXE with the DOS64 SDK, as the runtime tests stage it.

cmake_minimum_required(VERSION 3.25)
project(sdl2test LANGUAGES C)

find_package(SDL2 CONFIG REQUIRED)

add_executable(sdl2test sdl2test.c)
target_compile_options(sdl2test PRIVATE -Wall -Wextra)
target_link_libraries(sdl2test PRIVATE SDL2::SDL2)
set_target_properties(sdl2test PROPERTIES OUTPUT_NAME SDL2TEST SUFFIX ".EXE" C_STANDARD 17)

# The test's own gamepad takes the place of libdos64's joystick calls, which come with the rest of libdos64.
target_compile_definitions(sdl2test PRIVATE SDL2TEST_GAMEPAD)
target_link_options(sdl2test PRIVATE "LINKER:--allow-multiple-definition")