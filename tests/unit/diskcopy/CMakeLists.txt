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
# Tests of DISKCOPY's and DISKCOMP's disk image files, built from their own sources.

set(diskcopy "${PROJECT_SOURCE_DIR}/apps/diskcopy")

dos64_add_unit_test(diskcopy_tests SOURCES image_tests.cpp "${diskcopy}/image.c")
target_include_directories(diskcopy_tests PRIVATE "${diskcopy}")