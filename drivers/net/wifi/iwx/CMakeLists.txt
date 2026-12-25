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
# IWX.SYS: Intel's Wi-Fi 6 AX200 and Wi-Fi 6E AX210 on PCI Express, ported from OpenBSD's iwx(4) (ISC, on Intel's
# BSD-licensed iwlwifi modules), on DOS64's driver interface, a Wi-Fi device of the kernel's 802.11 layer. fw.c, nvm.c,
# cmd.c and rx.c touch no device: the host's unit tests compile them too.

cmake_minimum_required(VERSION 3.25)
project(iwx LANGUAGES C)

add_library(iwx MODULE iwx.c cmd.c fw.c nvm.c rx.c)
target_include_directories(iwx PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../../../lib/drvargs/include")
target_compile_options(iwx PRIVATE -Wall -Wextra -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
set_target_properties(iwx PROPERTIES OUTPUT_NAME IWX SUFFIX ".SYS" C_STANDARD 17)