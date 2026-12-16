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
# Text filters: the lines, searches, sorting, comparisons and pages of MORE, FIND, SORT and FC.

add_library(dos64_text STATIC src/chars.c src/diff.c src/find.c src/page.c src/sort.c)
target_include_directories(dos64_text PUBLIC include)
target_link_libraries(dos64_text PUBLIC dos64_nls)