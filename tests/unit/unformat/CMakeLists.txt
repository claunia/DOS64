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
# Tests of UNFORMAT's directory scan, built from its own source.

set(unformat "${PROJECT_SOURCE_DIR}/apps/unformat")

dos64_add_unit_test(unformat_tests SOURCES scan_tests.cpp "${unformat}/scan.c" "${unformat}/scan_exfat.c" LIBRARIES dos64_fs)
target_include_directories(unformat_tests PRIVATE "${unformat}" "${PROJECT_SOURCE_DIR}/tests/unit/fs")
# The in-memory image of lib/fs's tests, which names their images' directory; this test makes its own.
target_compile_definitions(unformat_tests PRIVATE DOS64_FS_IMAGES="")