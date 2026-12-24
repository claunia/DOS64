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
# BTRFS.IFS, btrfs read only as an installable file system (D392, D395), built with the DOS64 SDK as the other loadable
# drivers are: the driver's entry points, its lib/fs file system on the reader, GRUB's btrfs driver and RAID 6 recovery
# with DOS64's patches, miniLZO, the decompressors of zlib and Zstandard, the IFS adapter (drivers/fs/fsd.c) and the
# parts of lib/fs, lib/nls and lib/base it needs, all built freestanding, without the vector registers, as drivers are.

cmake_minimum_required(VERSION 3.25)
project(btrfs LANGUAGES C)

set(root "${CMAKE_CURRENT_SOURCE_DIR}/../../..")
set(lib "${root}/lib")
set(zlib "${root}/third_party/zlib")
set(zstd "${root}/third_party/zstd/lib")
set(minilzo "${root}/third_party/minilzo")

# GRUB's files with DOS64's patches applied, copied into the build directory.
set(SOURCE "${root}/third_party/grub-btrfs")
set(DIRECTORIES grub-core include)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/grub")
include("${root}/cmake/PrepareImportedSource.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches} "${SOURCE}/UPSTREAM.md")

set(own_sources btrfsifs.c btrfsfs.c reader.c compat.c "${CMAKE_CURRENT_SOURCE_DIR}/../dbcs.c"
                "${CMAKE_CURRENT_SOURCE_DIR}/../fsd.c")
set(imported_sources
    "${DESTINATION}/grub-core/disk/raid6_recover.c"
    "${minilzo}/minilzo.c"
    "${zlib}/adler32.c"
    "${zlib}/crc32.c"
    "${zlib}/inffast.c"
    "${zlib}/inflate.c"
    "${zlib}/inftrees.c"
    "${zlib}/zutil.c"
    "${zstd}/common/entropy_common.c"
    "${zstd}/common/error_private.c"
    "${zstd}/common/fse_decompress.c"
    "${zstd}/common/xxhash.c"
    "${zstd}/common/zstd_common.c"
    "${zstd}/decompress/huf_decompress.c"
    "${zstd}/decompress/zstd_ddict.c"
    "${zstd}/decompress/zstd_decompress.c"
    "${zstd}/decompress/zstd_decompress_block.c")
set(lib_sources
    "${lib}/base/src/format.c"
    "${lib}/base/src/string.c"
    "${lib}/fs/src/fs.c"
    "${lib}/fs/src/names.c"
    "${lib}/fs/src/path.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/nls.c")

add_library(btrfs MODULE ${own_sources} ${imported_sources} ${lib_sources})
target_include_directories(btrfs PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/.."
                                         "${DESTINATION}" "${DESTINATION}/include" "${minilzo}" "${zlib}" "${zstd}"
                                         "${lib}/base/include" "${lib}/fs/include" "${lib}/nls/include")
target_compile_options(btrfs PRIVATE -O2 -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
# zlib without its own allocator, which would need the C library's: the reader gives it one. Zstandard's decompressor
# alone, in C, without its legacy formats or the processor's vector instructions.
target_compile_definitions(btrfs PRIVATE Z_SOLO ZSTD_DISABLE_ASM ZSTD_LEGACY_SUPPORT=0 ZSTD_NO_INTRINSICS
                                         DYNAMIC_BMI2=0 NLS_DBCS_SYSTEM)
set_source_files_properties(${own_sources} ${lib_sources} PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
set_source_files_properties(${imported_sources} PROPERTIES COMPILE_OPTIONS "-w")
set_target_properties(btrfs PROPERTIES OUTPUT_NAME BTRFS C_STANDARD 17)
dos64_fsd(btrfs)