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
# Tests of FORMAT's XDF volumes, built from its own source.

set(format "${PROJECT_SOURCE_DIR}/apps/format")

dos64_add_unit_test(format_tests SOURCES xdfvolume_tests.cpp "${format}/xdfvolume.c" LIBRARIES dos64_fs dos64_floppy)
target_include_directories(format_tests PRIVATE "${format}" "${PROJECT_SOURCE_DIR}/tests/unit/fs")
# The in-memory image of lib/fs's tests, which names their images' directory; this test makes its own.
target_compile_definitions(format_tests PRIVATE DOS64_FS_IMAGES="")