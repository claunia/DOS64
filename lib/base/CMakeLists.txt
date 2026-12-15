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
# lib/base: freestanding memory, string and formatting helpers used by every other module.

add_library(dos64_base STATIC src/crc32.c src/format.c src/string.c)
target_include_directories(dos64_base PUBLIC include)

if(DOS64_HOST)
    target_compile_definitions(dos64_base PUBLIC DOS64_HOST=1)
else()
    # Freestanding images need the C library memory functions the compiler calls implicitly.
    target_sources(dos64_base PRIVATE src/libc_symbols.c)
    dos64_target_no_simd(dos64_base)
endif()