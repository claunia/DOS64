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
# lib/editor: what EDIT is made of below its screens: the text buffer and the syntax highlighting. It uses the C
# library: EDIT compiles its sources, and the host builds it for the tests.

add_library(dos64_editor STATIC src/buffer.c src/syntax.c)
target_include_directories(dos64_editor PUBLIC include)
target_link_libraries(dos64_editor PUBLIC dos64_nls)