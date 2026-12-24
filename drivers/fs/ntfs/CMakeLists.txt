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
# NTFS.IFS (D392, D393), built with the DOS64 SDK as the other loadable drivers are (D163): ntfsifs.c on the IFS
# interface, the NTFS reader of sources.cmake (Linux's driver and the layer that stands for Linux), and the parts of
# lib/base, lib/fs and lib/nls the aliases need, without SIMD, as drivers are.

cmake_minimum_required(VERSION 3.25)
project(ntfs LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../../lib")
set(driver_options -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)

include("${CMAKE_CURRENT_SOURCE_DIR}/sources.cmake")

add_library(ntfsread OBJECT)
dos64_ntfs_reader(ntfsread)
target_include_directories(ntfsread PRIVATE "${lib}/base/include")
target_compile_options(ntfsread PRIVATE ${driver_options} -w)

add_library(ntfs MODULE
    ntfsifs.c
    strings.c
    ../dbcs.c
    "${lib}/base/src/format.c"
    "${lib}/base/src/string.c"
    "${lib}/fs/src/names.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/nls.c")
target_include_directories(ntfs PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${lib}/base/include" "${lib}/fs/include"
                                        "${lib}/nls/include")
target_compile_options(ntfs PRIVATE -Wall -Wextra ${driver_options})
target_compile_definitions(ntfs PRIVATE NLS_DBCS_SYSTEM)
target_link_libraries(ntfs PRIVATE ntfsread)
set_target_properties(ntfs PROPERTIES OUTPUT_NAME NTFS C_STANDARD 17)
dos64_fsd(ntfs)