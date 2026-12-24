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
# EXT4.IFS, ext2, ext3 and ext4 read-only as an installable file system (D392, D394): ext4ifs.c over ext4's reader
# (ext4read.c) and lwext4 (third_party/lwext4), with the parts of lib/fs, lib/nls and lib/base it needs for names and
# aliases, built freestanding, without SIMD, as drivers are, lwext4 configured by generated/ext4_config.h. lwext4 needs
# only memcpy, memmove and memset, which the kernel exports to drivers, and the ext4_user_* allocation functions, which
# the driver defines.

cmake_minimum_required(VERSION 3.25)
project(ext4 LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../../lib")
set(lwext4 "${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/lwext4")
file(GLOB lwext4_sources "${lwext4}/src/*.c")

set(dos64_sources
    ext4ifs.c
    ext4read.c
    ../dbcs.c
    "${lib}/base/src/string.c"
    "${lib}/fs/src/names.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/nls.c")

add_library(ext4 MODULE ${dos64_sources} ${lwext4_sources})
target_include_directories(ext4 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${lwext4}/include" "${lib}/base/include"
                                        "${lib}/fs/include" "${lib}/nls/include")
target_compile_options(ext4 PRIVATE -O2 -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
target_compile_definitions(ext4 PRIVATE NLS_DBCS_SYSTEM)
set_source_files_properties(${dos64_sources} PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
set_source_files_properties(${lwext4_sources} PROPERTIES COMPILE_OPTIONS "-w")
set_target_properties(ext4 PROPERTIES OUTPUT_NAME EXT4 C_STANDARD 17)
dos64_fsd(ext4)