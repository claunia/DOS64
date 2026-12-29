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
# lib/pkg: DOS64's packages (D213), ZIPs compressed with Zstandard with their manifest, and resolving their
# dependencies, which PKG, SETUP and the host tools that make packages and images share. Programs compile its sources
# and link the SDK's Zstandard, zlib and mbedTLS; the host builds it for the tests and the tools, with those libraries
# built from the same submodules.

set(zstd "${PROJECT_SOURCE_DIR}/third_party/zstd/lib")
set(zlib "${PROJECT_SOURCE_DIR}/third_party/zlib")

file(GLOB zstd_sources "${zstd}/common/*.c" "${zstd}/compress/*.c" "${zstd}/decompress/*.c")
add_library(dos64_zstd STATIC ${zstd_sources})
target_include_directories(dos64_zstd SYSTEM PUBLIC "${zstd}")
target_compile_definitions(dos64_zstd PRIVATE ZSTD_DISABLE_ASM ZSTD_LEGACY_SUPPORT=0)

add_library(dos64_zlib STATIC
    "${zlib}/adler32.c"
    "${zlib}/compress.c"
    "${zlib}/crc32.c"
    "${zlib}/deflate.c"
    "${zlib}/infback.c"
    "${zlib}/inffast.c"
    "${zlib}/inflate.c"
    "${zlib}/inftrees.c"
    "${zlib}/trees.c"
    "${zlib}/uncompr.c"
    "${zlib}/zutil.c")
target_include_directories(dos64_zlib SYSTEM PUBLIC "${zlib}")

# mbedTLS with its default configuration, as the SDK's is but for what needs POSIX, for SHA-256 and the signatures'
# ECDSA, keys and PEM.
set(mbedtls "${PROJECT_SOURCE_DIR}/third_party/mbedtls")
file(GLOB mbedtls_sources "${mbedtls}/library/*.c")
add_library(dos64_mbedtls_full STATIC ${mbedtls_sources})
target_include_directories(dos64_mbedtls_full SYSTEM PUBLIC "${mbedtls}/include")
target_include_directories(dos64_mbedtls_full PRIVATE "${mbedtls}/library")

add_library(dos64_pkg STATIC src/groups.c src/index.c src/install.c src/manifest.c src/resolve.c src/sign.c src/zip.c)
target_include_directories(dos64_pkg PUBLIC include)
target_link_libraries(dos64_pkg PUBLIC dos64_base dos64_mbedtls_full dos64_zstd dos64_zlib)