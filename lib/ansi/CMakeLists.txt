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
# The ANSI escape sequence parser of ANSI.SYS (D126), and of LOCK's and LOGIN's screens, which are text files with
# ANSI's colours and cursor movements.

# src/screen.c, LOCK's and LOGIN's screens, uses DOS64's system calls: the programs compile it.
add_library(dos64_ansi STATIC src/parser.c)
target_include_directories(dos64_ansi PUBLIC include)