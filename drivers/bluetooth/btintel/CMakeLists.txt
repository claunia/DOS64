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
# BTINTEL.SYS: the setup of Intel's USB Bluetooth controllers of the TLV generation, such as the AX210's, whose
# firmware it loads from linux-firmware's ibt-* files (D377). fw.c touches no controller: the host's unit tests compile
# it too.

cmake_minimum_required(VERSION 3.25)
project(btintel LANGUAGES C)

add_library(btintel MODULE btintel.c fw.c)
target_include_directories(btintel PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../../lib/drvargs/include")
target_compile_options(btintel PRIVATE -Wall -Wextra -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
set_target_properties(btintel PROPERTIES OUTPUT_NAME BTINTEL SUFFIX ".SYS" C_STANDARD 17)