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
# VBOXSF.IFS, VirtualBox's shared folders as an installable file system (D392, D400): vboxsf.c, the VMM device's
# requests and HGCM (hgcm.c), the shared folders service's calls (shflcall.c), the folder as a volume (vboxsffs.c), the
# device's port (vmmport.c), drivers/fs's adapter from the FS_* entry points to lib/fs's volumes, and the parts of
# lib/fs, lib/nls and lib/base they need built in, without SIMD, as drivers are.

cmake_minimum_required(VERSION 3.25)
project(vboxsf LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")
set(fsd "${CMAKE_CURRENT_SOURCE_DIR}/../fs")

add_library(vboxsf MODULE
    vboxsf.c
    hgcm.c
    shflcall.c
    vboxsffs.c
    vmmport.c
    "${fsd}/dbcs.c"
    "${fsd}/fsd.c"
    "${lib}/base/src/format.c"
    "${lib}/base/src/string.c"
    "${lib}/fs/src/aliases.c"
    "${lib}/fs/src/fs.c"
    "${lib}/fs/src/names.c"
    "${lib}/fs/src/path.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/nls.c")
target_include_directories(vboxsf PRIVATE "${fsd}" "${lib}/base/include" "${lib}/fs/include" "${lib}/nls/include")
target_compile_options(vboxsf PRIVATE -Wall -Wextra -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
target_compile_definitions(vboxsf PRIVATE NLS_DBCS_SYSTEM)
set_target_properties(vboxsf PROPERTIES OUTPUT_NAME VBOXSF C_STANDARD 17)
dos64_fsd(vboxsf)