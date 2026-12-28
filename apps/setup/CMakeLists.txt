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
# Builds SETUP.EXE with the DOS64 SDK, and with it lib/part and lib/fs, which partition, format and write the disk,
# lib/efiboot for the UEFI boot entry, lib/pkg, which installs the packages, with Zstandard, zlib and mbedTLS, which
# it reads and checks them with, and lib/tui for its screens.

cmake_minimum_required(VERSION 3.25)
project(setup LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(setup
    cache.c
    install.c
    layout.c
    setup.c
    ui.c
    "${lib}/base/src/crc32.c"
    "${lib}/base/src/string.c"
    "${lib}/efiboot/src/efiboot.c"
    "${lib}/fs/src/aliases.c"
    "${lib}/fs/src/exfat.c"
    "${lib}/fs/src/exfat_format.c"
    "${lib}/fs/src/exfat_upcase.c"
    "${lib}/fs/src/fat.c"
    "${lib}/fs/src/fat_format.c"
    "${lib}/fs/src/format_common.c"
    "${lib}/fs/src/fs.c"
    "${lib}/fs/src/names.c"
    "${lib}/fs/src/path.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/console.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/dbcsfile.c"
    "${lib}/nls/src/nls.c"
    "${lib}/part/src/part.c"
    "${lib}/part/src/security.c"
    "${lib}/part/src/write.c"
    "${lib}/pkg/src/groups.c"
    "${lib}/pkg/src/index.c"
    "${lib}/pkg/src/install.c"
    "${lib}/pkg/src/manifest.c"
    "${lib}/pkg/src/resolve.c"
    "${lib}/pkg/src/sign.c"
    "${lib}/pkg/src/zip.c"
    "${lib}/tui/backend/dos64.c"
    "${lib}/tui/src/dialog.c"
    "${lib}/tui/src/menu.c"
    "${lib}/tui/src/screen.c"
    "${lib}/tui/src/views.c")
target_include_directories(setup PRIVATE "${lib}/base/include" "${lib}/efiboot/include" "${lib}/fs/include"
                                         "${lib}/nls/include" "${lib}/part/include" "${lib}/pkg/include"
                                         "${lib}/tui/include")
target_compile_options(setup PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
target_link_libraries(setup PRIVATE zstd z mbedcrypto)
set_target_properties(setup PROPERTIES OUTPUT_NAME SETUP SUFFIX ".EXE" C_STANDARD 17)