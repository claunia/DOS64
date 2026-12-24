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
# FAT.IFS, EXFAT.IFS and CDFS.IFS, the installable file systems of the volumes lib/fs reads, and their mini drivers
# FAT.MFS, EXFAT.MFS and CDFS.MFS, which boot DOS64 from them (D392): each local.c and drivers/fs's adapter over that
# file system's lib/fs driver, with the parts of lib/fs, lib/nls and lib/base it needs built in, without SIMD, as
# drivers are. A mini driver is the same sources built with FSD_MINI and FS_READ_ONLY_BUILD, which leave out of the
# adapter and of lib/fs's drivers everything that writes.

cmake_minimum_required(VERSION 3.25)
project(fs_local LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../../lib")

set(common
    local.c
    ../dbcs.c
    ../fsd.c
    "${lib}/base/src/format.c"
    "${lib}/base/src/string.c"
    "${lib}/fs/src/aliases.c"
    "${lib}/fs/src/fs.c"
    "${lib}/fs/src/names.c"
    "${lib}/fs/src/password.c"
    "${lib}/fs/src/path.c"
    "${lib}/fs/src/sha256.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/nls.c")

# Each driver: its target, its FS_NAME, lib/fs's driver of its file system and that driver's sources.
function(fs_local_driver target name driver)
    foreach(kind IFS MFS)
        string(TOLOWER "${target}_${kind}" t)
        add_library(${t} MODULE ${common} ${ARGN})
        target_include_directories(${t} PRIVATE "${lib}/base/include" "${lib}/fs/include" "${lib}/fs/src"
                                                "${lib}/nls/include")
        target_compile_options(${t} PRIVATE -Wall -Wextra -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe
                                            -ffunction-sections -fdata-sections)
        target_compile_definitions(${t} PRIVATE "FSD_NAME=\"${name}\"" "FSD_DRIVER=${driver}" NLS_DBCS_SYSTEM)
        set_target_properties(${t} PROPERTIES OUTPUT_NAME ${name} C_STANDARD 17)
        dos64_fsd(${t})
        # What no export reaches, the writing of a mini driver among it, is left out of the image.
        target_link_options(${t} PRIVATE "-Wl,-Xlink=-opt:ref")

        if(kind STREQUAL "MFS")
            target_compile_definitions(${t} PRIVATE FSD_MINI FS_READ_ONLY_BUILD)
            set_target_properties(${t} PROPERTIES SUFFIX ".MFS")
        endif()
    endforeach()
endfunction()

fs_local_driver(fat FAT fs_fat_driver "${lib}/fs/src/fat.c")
fs_local_driver(exfat EXFAT fs_exfat_driver "${lib}/fs/src/exfat.c" "${lib}/fs/src/exfat_upcase.c")
fs_local_driver(cdfs CDFS fs_iso9660_driver "${lib}/fs/src/iso9660.c")