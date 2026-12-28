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
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# Unit tests for PAINT, built for the host.

set(paint "${PROJECT_SOURCE_DIR}/apps/paint")

# paint.srs's STRINGTABLE 1 against strings.h's PT_STR_* values, named in trailing comments on both sides.
dos64_add_unit_test(paint_strings_tests SOURCES strings_tests.cpp)
target_compile_definitions(paint_strings_tests PRIVATE PAINT_DIR="${paint}")

# The .IMG codec's records, errors, golden bytes and round-trips (D465); img.c is pure logic. No
# include directory: apps/paint's strings.h would shadow the system's string.h.
dos64_add_unit_test(paint_img_tests SOURCES img_tests.cpp "${paint}/img.c")
# The drawing tools' patterns, stamp, lines, fill, shapes, Selection operations and text plot
# (D466); tools.c is pure logic. No include directory, as for img.c.
dos64_add_unit_test(paint_tools_tests SOURCES tools_tests.cpp "${paint}/tools.c" "${paint}/img.c")
# The .PAT codec's plane and bit layout, default set and round-trips (D467); pat.c is pure logic.
dos64_add_unit_test(paint_pat_tests SOURCES pat_tests.cpp "${paint}/pat.c")