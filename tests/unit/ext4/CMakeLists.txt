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
# Unit tests of the ext2, ext3 and ext4 reader of drivers/fs/ext4, built from its sources with lwext4 as the driver
# builds them, reading images make-images.sh builds with mke2fs and debugfs.

set(ext4 "${PROJECT_SOURCE_DIR}/drivers/fs/ext4")
set(lwext4 "${PROJECT_SOURCE_DIR}/third_party/lwext4")
set(DOS64_EXT4_IMAGES "${CMAKE_CURRENT_BINARY_DIR}/images")

add_custom_command(OUTPUT "${DOS64_EXT4_IMAGES}/ext4.img"
    COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/images/make-images.sh" "${DOS64_EXT4_IMAGES}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/images/make-images.sh"
    COMMENT "Building ext2, ext3 and ext4 test images"
    VERBATIM)
add_custom_target(ext4_test_images DEPENDS "${DOS64_EXT4_IMAGES}/ext4.img")

file(GLOB lwext4_sources "${lwext4}/src/*.c")
add_library(ext4_lwext4 STATIC ${lwext4_sources})
target_include_directories(ext4_lwext4 PUBLIC "${ext4}" "${lwext4}/include")
target_compile_options(ext4_lwext4 PRIVATE -w)
set_target_properties(ext4_lwext4 PROPERTIES C_STANDARD 17)

dos64_add_unit_test(ext4_tests SOURCES ext4read_tests.cpp "${ext4}/ext4read.c" LIBRARIES ext4_lwext4)
target_compile_definitions(ext4_tests PRIVATE DOS64_EXT4_IMAGES="${DOS64_EXT4_IMAGES}")
add_dependencies(ext4_tests ext4_test_images)
# EXT4.IFS through the kernel's router, made from its exports as the kernel makes a loaded FSD, on the same images; the
# test gives the FSH_* helpers and dos64k_* functions the driver and the router call.
set(kernel "${PROJECT_SOURCE_DIR}/kernel")

dos64_add_unit_test(ext4ifs_tests
    SOURCES ext4ifs_tests.cpp "${ext4}/ext4ifs.c" "${ext4}/ext4read.c" "${kernel}/src/fs/ifs.c"
    LIBRARIES ext4_lwext4 dos64_base dos64_fs)
target_include_directories(ext4ifs_tests PRIVATE "${kernel}/src" "${kernel}/include")
target_compile_definitions(ext4ifs_tests PRIVATE DOS64_EXT4_IMAGES="${DOS64_EXT4_IMAGES}" DOS64_KERNEL_BUILD=1)
target_compile_options(ext4ifs_tests PRIVATE -fdeclspec -Wno-ignored-attributes)
add_dependencies(ext4ifs_tests ext4_test_images)