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
# Bluetooth layer (D378), with headsets' voice through the Headset profile (D383). It compiles the kernel's SDP
# client, sdp.c, which is pure, for the sinks' and headsets' records; and for LE Audio headsets (D386), the kernel's ATT
# and GATT clients, and Google's liblc3, without LC3plus, built with SSE but not AVX, as its floating point runs between
# dos64k_fpu_begin() and dos64k_fpu_end(), its stack realigned for SSE.

cmake_minimum_required(VERSION 3.25)
project(btaudio LANGUAGES C)

set(bluetooth "${CMAKE_CURRENT_SOURCE_DIR}/../../bluetooth")

set(liblc3 "${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/liblc3")
file(GLOB liblc3_sources "${liblc3}/src/*.c")

add_library(btaudio_lc3 OBJECT ${liblc3_sources} lc3math.c)
target_include_directories(btaudio_lc3 PRIVATE "${liblc3}/include")
target_compile_definitions(btaudio_lc3 PRIVATE LC3_PLUS=0 LC3_PLUS_HR=0)
target_compile_options(btaudio_lc3 PRIVATE -O2 -ffreestanding -mno-avx -mstackrealign -fno-math-errno
                                           -mno-stack-arg-probe -w)
set_target_properties(btaudio_lc3 PROPERTIES C_STANDARD 17)

add_library(btaudio MODULE btaudio.c a2dp.c avdtp.c avrcp.c pace.c sbc.c at.c hsp.c headset.c hfprate.c bap.c leiso.c
                           leaudio.c "${bluetooth}/sdp.c" "${bluetooth}/att.c" "${bluetooth}/gatt.c"
                           $<TARGET_OBJECTS:btaudio_lc3>)
target_include_directories(btaudio PRIVATE "${bluetooth}" "${liblc3}/include"
                                          "${CMAKE_CURRENT_SOURCE_DIR}/../../../lib/drvargs/include")
target_compile_options(btaudio PRIVATE -O2 -Wall -Wextra -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
set_target_properties(btaudio PROPERTIES OUTPUT_NAME BTAUDIO SUFFIX ".SYS" C_STANDARD 17)