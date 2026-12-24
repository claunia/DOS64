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
#
# Unit tests for lib/fs. The filesystem tests read images make-images.sh builds with external tools.

set(DOS64_FS_IMAGES "${CMAKE_CURRENT_BINARY_DIR}/images")

add_custom_command(OUTPUT "${DOS64_FS_IMAGES}/fat32.img" "${DOS64_FS_IMAGES}/plain.iso"
    "${DOS64_FS_IMAGES}/joliet.iso" "${DOS64_FS_IMAGES}/rockridge.iso" "${DOS64_FS_IMAGES}/eltorito.iso"
    "${DOS64_FS_IMAGES}/exfat.img"
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/images/make-images.sh" "${DOS64_FS_IMAGES}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/images/make-images.sh" "${CMAKE_CURRENT_SOURCE_DIR}/images/content.sh"
        "${CMAKE_CURRENT_SOURCE_DIR}/images/exfat.img.xz"
    COMMENT "Building filesystem test images"
    VERBATIM)
add_custom_target(fs_test_images DEPENDS "${DOS64_FS_IMAGES}/fat32.img")

dos64_add_unit_test(fs_tests
    SOURCES
        cdfs_tests.cpp
        check_tests.cpp
        codepage_tests.cpp
        cross_tests.cpp
        eltorito_tests.cpp
        exfat_format_tests.cpp
        exfat_tests.cpp
        exfat_write_tests.cpp
        failure_tests.cpp
        fat_format_tests.cpp
        fat_tests.cpp
        fat_write_tests.cpp
        iso9660_tests.cpp
        master_tests.cpp
        names_tests.cpp
        password_tests.cpp
        path_tests.cpp
    LIBRARIES dos64_fs)
target_compile_definitions(fs_tests PRIVATE DOS64_FS_IMAGES="${DOS64_FS_IMAGES}"
                                           DOS64_DBCS_SYS="${DOS64_DBCS_SYS}")

# The tests of short names in double-byte code pages read the DBCS.SYS the build makes.
add_dependencies(fs_tests fs_test_images dos64_dbcs_sys)

# Writes the High Sierra and CD-i images tests/lemu/m30-cdfs reads on DOS64.
add_executable(cdimage_write cdimage_write.cpp)