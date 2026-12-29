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
# Builds PKG.EXE with the DOS64 SDK, and with it lib/pkg, which links the SDK's Zstandard, zlib and mbedTLS, and
# lib/efiboot, which puts DOS64's loader on the EFI System partition when DOS64 is upgraded.

cmake_minimum_required(VERSION 3.25)
project(pkg LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(pkg
    autoexec.c
    config.c
    fdnpkg.c
    filesys.c
    http.c
    pkg.c
    repository.c
    target.c
    tui.c
    "${lib}/base/src/crc32.c"
    "${lib}/base/src/string.c"
    "${lib}/efiboot/src/efiboot.c"
    "${lib}/efiboot/src/esp.c"
    "${lib}/fs/src/aliases.c"
    "${lib}/fs/src/fat.c"
    "${lib}/fs/src/fat_format.c"
    "${lib}/fs/src/format_common.c"
    "${lib}/fs/src/fs.c"
    "${lib}/fs/src/names.c"
    "${lib}/fs/src/path.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/console.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/nls.c"
    "${lib}/part/src/part.c"
    "${lib}/part/src/security.c"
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
target_include_directories(pkg PRIVATE "${lib}/base/include" "${lib}/efiboot/include" "${lib}/fs/include"
                                       "${lib}/nls/include" "${lib}/part/include" "${lib}/pkg/include"
                                       "${lib}/tui/include")
target_compile_options(pkg PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
target_link_libraries(pkg PRIVATE dos64tls zstd z mbedtls mbedx509 mbedcrypto)
set_target_properties(pkg PROPERTIES OUTPUT_NAME PKG SUFFIX ".EXE" C_STANDARD 17)