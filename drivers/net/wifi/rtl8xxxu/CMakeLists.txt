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
# RTL8XXXU.SYS: Realtek's RTL8188CUS, RTL8192CU and RTL8188EUS USB Wi-Fi adapters, ported from OpenBSD's urtwn(4)
# and rtwn (ISC), on DOS64's driver interface, a Wi-Fi device of the kernel's 802.11 layer. cam.c, rom.c, rx.c,
# tables.c and tx.c touch no device: the host's unit tests compile them too.

cmake_minimum_required(VERSION 3.25)
project(rtl8xxxu LANGUAGES C)

add_library(rtl8xxxu MODULE rtl8xxxu.c cam.c ht.c rom.c rx.c tables.c tx.c)
target_include_directories(rtl8xxxu PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../../../lib/drvargs/include")
target_compile_options(rtl8xxxu PRIVATE -Wall -Wextra -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
set_target_properties(rtl8xxxu PROPERTIES OUTPUT_NAME RTL8XXXU SUFFIX ".SYS" C_STANDARD 17)