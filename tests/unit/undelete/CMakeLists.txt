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
# Unit tests for lib/undelete, delete protection's files.

dos64_add_unit_test(undelete_tests SOURCES undelete_tests.cpp LIBRARIES dos64_undelete)

# UNDELETE's disk reader, from its own source, on volumes lib/fs makes.
set(undelete "${PROJECT_SOURCE_DIR}/apps/undelete")

dos64_add_unit_test(undelete_disk_tests SOURCES disk_tests.cpp "${undelete}/disk.c" LIBRARIES dos64_fs)
target_include_directories(undelete_disk_tests PRIVATE "${undelete}" "${PROJECT_SOURCE_DIR}/tests/unit/fs")
target_compile_definitions(undelete_disk_tests PRIVATE DOS64_FS_IMAGES="")