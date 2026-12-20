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
# lib/fs: file names, paths and the FAT, exFAT and ISO9660 filesystems.

add_library(dos64_fs STATIC
    src/aliases.c
    src/check.c
    src/eltorito.c
    src/exfat.c
    src/exfat_format.c
    src/exfat_upcase.c
    src/fat.c
    src/fat_format.c
    src/format_common.c
    src/fs.c
    src/iso9660.c
    src/master.c
    src/names.c
    src/password.c
    src/path.c
    src/sha256.c)
target_include_directories(dos64_fs PUBLIC include)
target_link_libraries(dos64_fs PUBLIC dos64_base dos64_nls)

if(NOT DOS64_HOST)
    dos64_target_no_simd(dos64_fs)
endif()