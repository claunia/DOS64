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
# RTL8139.SYS: Realtek's RTL8139 Fast Ethernet cards, on DOS64's Linux driver interface (D128).

cmake_minimum_required(VERSION 3.25)
project(rtl8139 LANGUAGES C)

set(linux "${CMAKE_CURRENT_SOURCE_DIR}/../linux")

add_library(rtl8139 MODULE rtl8139.c "${linux}/linux.c")
target_include_directories(rtl8139 PRIVATE "${linux}/include" "${linux}/../../../lib/drvargs/include")
target_compile_options(rtl8139 PRIVATE -Wall -Wextra -mgeneral-regs-only)
set_target_properties(rtl8139 PROPERTIES OUTPUT_NAME RTL8139 SUFFIX ".SYS" C_STANDARD 17)