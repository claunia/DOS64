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
# Unit tests for SMB.SYS's protocol (drivers/smb), built for the host.

# mbedTLS's primitives, as SMB.SYS links them from the SDK (libmbedcrypto_driver), built for the host's tests with the
# same configuration (D148).
set(mbedtls "${PROJECT_SOURCE_DIR}/third_party/mbedtls")
set(mbedtls_driver "${PROJECT_SOURCE_DIR}/sdk/mbedtls/driver")

add_library(dos64_mbedcrypto STATIC
    mbedtls_host.c
    "${mbedtls}/library/aes.c"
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

set(smb "${PROJECT_SOURCE_DIR}/drivers/smb")

dos64_add_unit_test(smb_tests
    SOURCES crypto_tests.cpp ntlm_tests.cpp rpc_tests.cpp samr_tests.cpp smb1_tests.cpp smb2_tests.cpp
            smbfs_tests.cpp "${smb}/crypto.c" "${smb}/ntlm.c" "${smb}/rpc.c" "${smb}/samr.c" "${smb}/smb1.c"
            "${smb}/smb2.c" "${smb}/smbfs.c"
    LIBRARIES dos64_base dos64_fs dos64_mbedcrypto)
target_include_directories(smb_tests PRIVATE "${smb}")