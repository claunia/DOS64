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
# E1000.SYS and E1000E.SYS: Intel's gigabit cards, the PCI and the PCI Express ones, on DOS64's Linux driver interface
# (D128).

cmake_minimum_required(VERSION 3.25)
project(e1000 LANGUAGES C)

set(linux "${CMAKE_CURRENT_SOURCE_DIR}/../linux")

foreach(target e1000 e1000e)
    add_library(${target} MODULE e1000.c "${linux}/linux.c")
    target_include_directories(${target} PRIVATE "${linux}/include" "${linux}/../../../lib/drvargs/include")
    target_compile_options(${target} PRIVATE -Wall -Wextra -mgeneral-regs-only)
    string(TOUPPER ${target} name)
    set_target_properties(${target} PROPERTIES OUTPUT_NAME ${name} SUFFIX ".SYS" C_STANDARD 17)
endforeach()

target_compile_definitions(e1000e PRIVATE E1000E)