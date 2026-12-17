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
#
# lib/dpmi: what the DPMI host checks and computes about segment descriptors, for the kernel and the VDM.

add_library(dos64_dpmi STATIC src/descriptor.c)
target_include_directories(dos64_dpmi PUBLIC include)

if(NOT DOS64_HOST)
    dos64_target_no_simd(dos64_dpmi)
endif()