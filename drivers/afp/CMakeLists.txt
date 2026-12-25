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
# AFP.IFS, the AFP client as an installable file system (D392, D398): afp.c, the protocol's sources beside it written
# from Apple's documentation, drivers/fs's adapter from the FS_* entry points to lib/fs's volumes, lib/smb's DES, MD5
# and NTLM (Microsoft's UAMs), the parts of lib/fs, lib/nls and lib/base they need built in, without SIMD, as drivers
# are, and mbedTLS's bignum for Diffie-Hellman from the SDK's libmbedcrypto_driver.

cmake_minimum_required(VERSION 3.25)
project(afp LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")
set(fsd "${CMAKE_CURRENT_SOURCE_DIR}/../fs")

add_library(afp MODULE
    afp.c
    afpcall.c
    afpfs.c
    afpname.c
    afpsrv.c
    cast128.c
    dsi.c
    logon.c
    "${fsd}/dbcs.c"
    "${fsd}/fsd.c"
    "${lib}/base/src/format.c"
    "${lib}/base/src/string.c"
    "${lib}/fs/src/aliases.c"
    "${lib}/fs/src/fs.c"
    "${lib}/fs/src/names.c"
    "${lib}/fs/src/path.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/macencoding.c"
    "${lib}/nls/src/macencodings.c"
    "${lib}/nls/src/nls.c"
    "${lib}/nls/src/normalize.c"
    "${lib}/nls/src/normalize_data.c"
    "${lib}/smb/src/crypto.c"
    "${lib}/smb/src/ntlm.c")
target_include_directories(afp PRIVATE "${fsd}" "${lib}/base/include" "${lib}/fs/include" "${lib}/nls/include"
                                       "${lib}/smb/include")
target_compile_options(afp PRIVATE -Wall -Wextra -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
target_compile_definitions(afp PRIVATE "MBEDTLS_CONFIG_FILE=<mbedtls/driver_config.h>" NLS_DBCS_SYSTEM)
target_link_libraries(afp PRIVATE mbedcrypto_driver)
set_target_properties(afp PROPERTIES OUTPUT_NAME AFP C_STANDARD 17)
dos64_fsd(afp)