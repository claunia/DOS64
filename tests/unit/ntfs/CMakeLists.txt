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
# Unit tests for the NTFS reader (drivers/fs/ntfs and third_party/linux-ntfs), built for the host. They read
# images/ntfs.img.xz, which make-image.sh made with ntfs-3g and wimlib, and images/windows.img.xz, which
# make-windows-image.ps1 made on Windows 11.

include("${PROJECT_SOURCE_DIR}/drivers/fs/ntfs/sources.cmake")

set(DOS64_NTFS_IMAGE "${CMAKE_CURRENT_BINARY_DIR}/ntfs.img")

add_custom_command(OUTPUT "${DOS64_NTFS_IMAGE}"
    COMMAND python3 -c "import lzma, sys; open(sys.argv[2], 'wb').write(lzma.open(sys.argv[1]).read())"
        "${CMAKE_CURRENT_SOURCE_DIR}/images/ntfs.img.xz" "${DOS64_NTFS_IMAGE}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/images/ntfs.img.xz"
    COMMENT "Uncompressing the NTFS test image"
    VERBATIM)
set(DOS64_NTFS_WINDOWS_IMAGE "${CMAKE_CURRENT_BINARY_DIR}/windows.img")

add_custom_command(OUTPUT "${DOS64_NTFS_WINDOWS_IMAGE}"
    COMMAND python3 -c "import lzma, sys; open(sys.argv[2], 'wb').write(lzma.open(sys.argv[1]).read())"
        "${CMAKE_CURRENT_SOURCE_DIR}/images/windows.img.xz" "${DOS64_NTFS_WINDOWS_IMAGE}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/images/windows.img.xz"
    COMMENT "Uncompressing the NTFS test image Windows made"
    VERBATIM)
add_custom_target(ntfs_test_image DEPENDS "${DOS64_NTFS_IMAGE}" "${DOS64_NTFS_WINDOWS_IMAGE}")

add_library(ntfs_reader_host STATIC)
dos64_ntfs_reader(ntfs_reader_host)

dos64_add_unit_test(ntfs_tests SOURCES ntfs_tests.cpp LIBRARIES ntfs_reader_host dos64_base)
target_include_directories(ntfs_tests PRIVATE images)
target_compile_definitions(ntfs_tests PRIVATE DOS64_NTFS_IMAGE="${DOS64_NTFS_IMAGE}")
add_dependencies(ntfs_tests ntfs_test_image)

dos64_add_unit_test(ntfs_windows_tests SOURCES windows_tests.cpp LIBRARIES ntfs_reader_host dos64_base)
target_compile_definitions(ntfs_windows_tests PRIVATE DOS64_NTFS_WINDOWS_IMAGE="${DOS64_NTFS_WINDOWS_IMAGE}")
add_dependencies(ntfs_windows_tests ntfs_test_image)

# NTFS.IFS's entry points through the kernel's router, on the same image. <dos64/ifs.h> and <dos64/driver.h> declare
# the kernel's exports, whose __declspec the host has no use for; the test defines the FSH_* helpers as the kernel does.
set(kernel "${PROJECT_SOURCE_DIR}/kernel")

dos64_add_unit_test(ntfsifs_tests
    SOURCES ntfsifs_tests.cpp "${PROJECT_SOURCE_DIR}/drivers/fs/ntfs/ntfsifs.c" "${kernel}/src/fs/ifs.c"
    LIBRARIES ntfs_reader_host dos64_base dos64_fs)
target_include_directories(ntfsifs_tests PRIVATE images "${kernel}/src" "${kernel}/include")
target_compile_definitions(ntfsifs_tests PRIVATE DOS64_NTFS_IMAGE="${DOS64_NTFS_IMAGE}" DOS64_KERNEL_BUILD=1)
target_compile_options(ntfsifs_tests PRIVATE -fdeclspec -Wno-ignored-attributes)
add_dependencies(ntfsifs_tests ntfs_test_image)