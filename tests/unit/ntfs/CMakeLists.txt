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
# Unit tests for the NTFS reader (drivers/ifs/ntfs and third_party/linux-ntfs), built for the host. They read
# images/ntfs.img.xz, which make-image.sh made with ntfs-3g and wimlib.

include("${PROJECT_SOURCE_DIR}/drivers/ifs/ntfs/sources.cmake")

set(DOS64_NTFS_IMAGE "${CMAKE_CURRENT_BINARY_DIR}/ntfs.img")

add_custom_command(OUTPUT "${DOS64_NTFS_IMAGE}"
    COMMAND python3 -c "import lzma, sys; open(sys.argv[2], 'wb').write(lzma.open(sys.argv[1]).read())"
        "${CMAKE_CURRENT_SOURCE_DIR}/images/ntfs.img.xz" "${DOS64_NTFS_IMAGE}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/images/ntfs.img.xz"
    COMMENT "Uncompressing the NTFS test image"
    VERBATIM)
add_custom_target(ntfs_test_image DEPENDS "${DOS64_NTFS_IMAGE}")

add_library(ntfs_reader_host STATIC)
dos64_ntfs_reader(ntfs_reader_host)

dos64_add_unit_test(ntfs_tests SOURCES ntfs_tests.cpp LIBRARIES ntfs_reader_host dos64_base)
target_include_directories(ntfs_tests PRIVATE images)
target_compile_definitions(ntfs_tests PRIVATE DOS64_NTFS_IMAGE="${DOS64_NTFS_IMAGE}")
add_dependencies(ntfs_tests ntfs_test_image)