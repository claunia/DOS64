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
# Unit tests for the kernel's checks of passwords (kernel/src/fs/passwords.c), on the filesystem tests' images.

set(kernel "${PROJECT_SOURCE_DIR}/kernel/src")

dos64_add_unit_test(passwords_tests SOURCES passwords_tests.cpp "${kernel}/fs/passwords.c" LIBRARIES dos64_fs)
target_include_directories(passwords_tests PRIVATE "${kernel}" "${PROJECT_SOURCE_DIR}/tests/unit/fs")
target_compile_definitions(passwords_tests PRIVATE DOS64_FS_IMAGES="${CMAKE_CURRENT_BINARY_DIR}/../fs/images")
add_dependencies(passwords_tests fs_test_images)