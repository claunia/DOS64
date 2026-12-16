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
# lib/mouse: PS/2 mouse packets, and the state of a mouse driver as INT 33h programs see it.

add_library(dos64_mouse STATIC src/mouse.c src/ps2.c)
target_include_directories(dos64_mouse PUBLIC include)

if(NOT DOS64_HOST)
    dos64_target_no_simd(dos64_mouse)
endif()