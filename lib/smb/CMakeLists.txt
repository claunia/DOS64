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
# lib/smb: SMB's hashes and ciphers, and NTLMv2 in SPNEGO, which SMB.SYS's client and SERVER.EXE share, and whose DES
# and MD5 AFP.IFS's logons use (D398); each compiles its sources, and the host builds it for the tests.

# mbedTLS's primitives, as SMB.SYS links them from the SDK (libmbedcrypto_driver), built for the host's tests with the
# same configuration (D148), big numbers among them for AFP.IFS's Diffie-Hellman logons (D398).
set(mbedtls "${PROJECT_SOURCE_DIR}/third_party/mbedtls")
set(mbedtls_driver "${PROJECT_SOURCE_DIR}/sdk/mbedtls/driver")

add_library(dos64_mbedcrypto STATIC
    src/mbedtls_host.c
    "${mbedtls}/library/aes.c"
    "${mbedtls}/library/bignum.c"
    "${mbedtls}/library/bignum_core.c"
    "${mbedtls}/library/ccm.c"
    "${mbedtls}/library/cipher.c"
    "${mbedtls}/library/cipher_wrap.c"
    "${mbedtls}/library/cmac.c"
    "${mbedtls}/library/constant_time.c"
    "${mbedtls}/library/gcm.c"
    "${mbedtls}/library/md.c"
    "${mbedtls}/library/md5.c"
    "${mbedtls}/library/platform.c"
    "${mbedtls}/library/platform_util.c"
    "${mbedtls}/library/sha1.c"
    "${mbedtls}/library/sha256.c"
    "${mbedtls}/library/sha512.c")
target_include_directories(dos64_mbedcrypto SYSTEM PUBLIC "${mbedtls}/include" "${mbedtls_driver}")
target_include_directories(dos64_mbedcrypto PRIVATE "${mbedtls}/library")
target_compile_definitions(dos64_mbedcrypto PUBLIC "MBEDTLS_CONFIG_FILE=\"driver_config.h\"")

add_library(dos64_smb STATIC src/crypto.c src/ntlm.c)
target_include_directories(dos64_smb PUBLIC include)
target_link_libraries(dos64_smb PUBLIC dos64_base dos64_mbedcrypto)