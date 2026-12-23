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
# BTAUDIO.SYS, Bluetooth headphones and speakers through A2DP and AVRCP, a loadable audio driver over the kernel's
# Bluetooth layer (D378). It compiles the kernel's SDP client, sdp.c, which is pure, for the sinks' records.

cmake_minimum_required(VERSION 3.25)
project(btaudio LANGUAGES C)

set(bluetooth "${CMAKE_CURRENT_SOURCE_DIR}/../../bluetooth")

add_library(btaudio MODULE btaudio.c a2dp.c avdtp.c avrcp.c pace.c sbc.c "${bluetooth}/sdp.c")
target_include_directories(btaudio PRIVATE "${bluetooth}")
target_compile_options(btaudio PRIVATE -O2 -Wall -Wextra -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
set_target_properties(btaudio PROPERTIES OUTPUT_NAME BTAUDIO SUFFIX ".SYS" C_STANDARD 17)