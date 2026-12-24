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
# The installable file systems' drivers, built with the SDK as the other loadable drivers are (D163), staged in \DOS64
# for IFS= and DEVLOAD (D392): FAT.IFS, EXFAT.IFS and CDFS.IFS, with their mini drivers FAT.MFS, EXFAT.MFS and
# CDFS.MFS beside DOS64.SYS, whose loader reads the boot volume's; NTFS.IFS, UDF.IFS, EXT4.IFS, ext2, ext3 and ext4
# read-only, and BTRFS.IFS, btrfs read-only.

if(DOS64_BUILD_SDK)
    dos64_add_sdk_program(fs-local "${CMAKE_CURRENT_SOURCE_DIR}/local" FAT.IFS EXFAT.IFS CDFS.IFS FAT.MFS EXFAT.MFS
                          CDFS.MFS)

    foreach(name FAT EXFAT CDFS)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/fs-local/${name}.IFS" DESTINATION DOS64/${name}.IFS
                         DEPENDS sdk-program-fs-local)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/fs-local/${name}.MFS" DESTINATION ${name}.MFS
                         DEPENDS sdk-program-fs-local)
    endforeach()

    dos64_add_sdk_program(fs-ext4 "${CMAKE_CURRENT_SOURCE_DIR}/ext4" EXT4.IFS)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/fs-ext4/EXT4.IFS" DESTINATION DOS64/EXT4.IFS
                     DEPENDS sdk-program-fs-ext4)

    dos64_add_sdk_program(fs-ntfs "${CMAKE_CURRENT_SOURCE_DIR}/ntfs" NTFS.IFS)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/fs-ntfs/NTFS.IFS" DESTINATION DOS64/NTFS.IFS
                     DEPENDS sdk-program-fs-ntfs)

    dos64_add_sdk_program(fs-udf "${CMAKE_CURRENT_SOURCE_DIR}/udf" UDF.IFS)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/fs-udf/UDF.IFS" DESTINATION DOS64/UDF.IFS
                     DEPENDS sdk-program-fs-udf)

    dos64_add_sdk_program(fs-btrfs "${CMAKE_CURRENT_SOURCE_DIR}/btrfs" BTRFS.IFS)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/fs-btrfs/BTRFS.IFS" DESTINATION DOS64/BTRFS.IFS
                     DEPENDS sdk-program-fs-btrfs)
endif()