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
# Unit tests for the btrfs reader (drivers/fs/btrfs), built for the host: GRUB's btrfs driver from
# third_party/grub-btrfs with DOS64's patches, miniLZO, and the host's builds of DOS64's zlib and Zstandard; and of
# BTRFS.IFS's lib/fs file system over it (btrfsfs.c). The tests read images make-images.sh builds with mkfs.btrfs.

set(btrfs "${PROJECT_SOURCE_DIR}/drivers/fs/btrfs")

# GRUB's files with DOS64's patches applied, copied into the build directory.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/grub-btrfs")
set(DIRECTORIES grub-core include)
set(PATCHES "${btrfs}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/grub")
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches} "${SOURCE}/UPSTREAM.md")

set(DOS64_BTRFS_IMAGES "${CMAKE_CURRENT_BINARY_DIR}/images")

add_custom_command(OUTPUT "${DOS64_BTRFS_IMAGES}/.made"
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/images/make-images.sh" "${DOS64_BTRFS_IMAGES}"
    COMMAND "${CMAKE_COMMAND}" -E touch "${DOS64_BTRFS_IMAGES}/.made"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/images/make-images.sh" "${CMAKE_CURRENT_SOURCE_DIR}/images/content.sh"
        "${CMAKE_CURRENT_SOURCE_DIR}/images/raid.img.xz"
    COMMENT "Building btrfs test images"
    VERBATIM)
add_custom_target(btrfs_test_images DEPENDS "${DOS64_BTRFS_IMAGES}/.made")

set(minilzo "${PROJECT_SOURCE_DIR}/third_party/minilzo/minilzo.c")
set(raid6 "${DESTINATION}/grub-core/disk/raid6_recover.c")

dos64_add_unit_test(btrfs_tests
    SOURCES btrfs_tests.cpp btrfsfs_tests.cpp "${btrfs}/reader.c" "${btrfs}/compat.c" "${btrfs}/btrfsfs.c" "${raid6}"
            "${minilzo}"
    LIBRARIES dos64_zlib dos64_zstd dos64_fs dos64_nls dos64_base)
target_include_directories(btrfs_tests PRIVATE "${btrfs}" "${DESTINATION}" "${DESTINATION}/include"
                                               "${PROJECT_SOURCE_DIR}/third_party/minilzo")
target_compile_definitions(btrfs_tests PRIVATE DOS64_BTRFS_IMAGES="${DOS64_BTRFS_IMAGES}")
set_source_files_properties("${raid6}" "${minilzo}" PROPERTIES COMPILE_OPTIONS "-w")
add_dependencies(btrfs_tests btrfs_test_images)