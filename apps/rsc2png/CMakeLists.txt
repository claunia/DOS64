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
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# Builds RSC2PNG.EXE with the DOS64 SDK: converts GEM .RSC icons to PNG (D344).

cmake_minimum_required(VERSION 3.25)
project(rsc2png LANGUAGES C)

add_executable(rsc2png rsc2png.c)
target_include_directories(rsc2png PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/stb")
target_compile_options(rsc2png PRIVATE -Wall -Wextra)
set_target_properties(rsc2png PROPERTIES OUTPUT_NAME RSC2PNG SUFFIX ".EXE" C_STANDARD 17)
