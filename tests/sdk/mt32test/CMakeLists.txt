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
# Builds MT32TEST.EXE with the DOS64 SDK, as the runtime tests stage it.

cmake_minimum_required(VERSION 3.25)
project(mt32test LANGUAGES C CXX) # libmt32emu is C++ behind its C interface

find_package(MT32Emu CONFIG REQUIRED)

add_executable(mt32test mt32test.c)
target_compile_options(mt32test PRIVATE -Wall -Wextra)
target_link_libraries(mt32test PRIVATE MT32Emu::mt32emu)
set_target_properties(mt32test PROPERTIES OUTPUT_NAME MT32TEST SUFFIX ".EXE" C_STANDARD 17)