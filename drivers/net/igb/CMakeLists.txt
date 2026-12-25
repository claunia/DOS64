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
# IGB.SYS: Intel's 82575, 82576, 82580, I350 and I210 controllers, on DOS64's Linux driver interface (D128).

cmake_minimum_required(VERSION 3.25)
project(igb LANGUAGES C)

set(linux "${CMAKE_CURRENT_SOURCE_DIR}/../linux")

add_library(igb MODULE igb.c "${linux}/linux.c")
target_include_directories(igb PRIVATE "${linux}/include" "${linux}/../../../lib/drvargs/include")
target_compile_options(igb PRIVATE -Wall -Wextra -mgeneral-regs-only)
set_target_properties(igb PROPERTIES OUTPUT_NAME IGB SUFFIX ".SYS" C_STANDARD 17)