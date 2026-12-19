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
# Builds PKG.EXE with the DOS64 SDK, and with it lib/pkg, which links the SDK's Zstandard, zlib and mbedTLS.

cmake_minimum_required(VERSION 3.25)
project(pkg LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(pkg
    pkg.c
    repository.c
    target.c
    "${lib}/base/src/crc32.c"
    "${lib}/pkg/src/index.c"
    "${lib}/pkg/src/install.c"
    "${lib}/pkg/src/manifest.c"
    "${lib}/pkg/src/resolve.c"
    "${lib}/pkg/src/sign.c"
    "${lib}/pkg/src/zip.c")
target_include_directories(pkg PRIVATE "${lib}/base/include" "${lib}/pkg/include")
target_compile_options(pkg PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
target_link_libraries(pkg PRIVATE zstd z mbedtls mbedx509 mbedcrypto)
set_target_properties(pkg PROPERTIES OUTPUT_NAME PKG SUFFIX ".EXE" C_STANDARD 17)