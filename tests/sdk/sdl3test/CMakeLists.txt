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
# Builds SDL3TEST.EXE with the DOS64 SDK, as the runtime tests stage it.

cmake_minimum_required(VERSION 3.25)
project(sdl3test LANGUAGES C)

find_package(SDL3 CONFIG REQUIRED)

add_executable(sdl3test sdl3test.c)
target_compile_options(sdl3test PRIVATE -Wall -Wextra)
target_link_libraries(sdl3test PRIVATE SDL3::SDL3)
set_target_properties(sdl3test PROPERTIES OUTPUT_NAME SDL3TEST SUFFIX ".EXE" C_STANDARD 17)

# The test's own gamepad takes the place of libdos64's joystick calls, which come with the rest of libdos64.
target_compile_definitions(sdl3test PRIVATE SDL3TEST_GAMEPAD)
target_link_options(sdl3test PRIVATE "LINKER:--allow-multiple-definition")