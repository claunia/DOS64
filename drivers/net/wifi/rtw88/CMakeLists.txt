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
#
# RTW88.SYS: Realtek's RTL8811CU and RTL8821CU USB Wi-Fi adapters, ported from Linux's rtw88 (BSD-3-Clause, of its
# dual licence), on DOS64's driver interface, a Wi-Fi device of the kernel's 802.11 layer. chip.c, phy.c, port.c, ra.c,
# rx.c, sec.c, tx.c and tables.c touch no device: the host's unit tests compile them too.

cmake_minimum_required(VERSION 3.25)
project(rtw88 LANGUAGES C)

add_library(rtw88 MODULE rtw88.c chip.c phy.c port.c ra.c rx.c sec.c tables.c tx.c)
target_include_directories(rtw88 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../../../lib/drvargs/include")
target_compile_options(rtw88 PRIVATE -Wall -Wextra -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
set_target_properties(rtw88 PROPERTIES OUTPUT_NAME RTW88 SUFFIX ".SYS" C_STANDARD 17)