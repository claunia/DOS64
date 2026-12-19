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
# Tests of DEFRAG's volume model and moves, built from its own sources, on volumes lib/fs makes.

set(defrag "${PROJECT_SOURCE_DIR}/apps/defrag")

dos64_add_unit_test(defrag_tests
                    SOURCES volume_tests.cpp move_tests.cpp optimize_tests.cpp sort_tests.cpp map_tests.cpp
                            "${defrag}/volume.c" "${defrag}/move.c" "${defrag}/optimize.c" "${defrag}/sort.c"
                            "${defrag}/map.c"
                    LIBRARIES dos64_fs)
target_include_directories(defrag_tests PRIVATE "${defrag}" "${PROJECT_SOURCE_DIR}/tests/unit/fs")

# The in-memory image of lib/fs's tests, which names their images' directory; these tests make their own.
target_compile_definitions(defrag_tests PRIVATE DOS64_FS_IMAGES="")