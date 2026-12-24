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
# ext4's reader (ext4read.c) over lwext4 (third_party/lwext4), the library EXT4.IFS will link: built freestanding,
# without SIMD, as drivers are, lwext4 configured by generated/ext4_config.h. lwext4 needs only memcpy, memmove and
# memset, which the kernel exports to drivers, and the ext4_user_* allocation functions, which the driver defines.

cmake_minimum_required(VERSION 3.25)
project(ext4 LANGUAGES C)

set(lwext4 "${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/lwext4")
file(GLOB lwext4_sources "${lwext4}/src/*.c")

add_library(ext4read STATIC ext4read.c ${lwext4_sources})
target_include_directories(ext4read PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${lwext4}/include")
target_compile_options(ext4read PRIVATE -O2 -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
set_source_files_properties(ext4read.c PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
set_source_files_properties(${lwext4_sources} PROPERTIES COMPILE_OPTIONS "-w")
set_target_properties(ext4read PROPERTIES C_STANDARD 17)