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
# SMB.SYS, the SMB client as a loadable network redirector (D147): smb.c, with lib/smb and the parts of lib/fs, lib/nls
# and lib/base it needs built in, without SIMD, as drivers are, and mbedTLS's primitives for signing from the SDK's
# libmbedcrypto_driver (D148).

cmake_minimum_required(VERSION 3.25)
project(smb LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_library(smb MODULE
    smb.c
    "${lib}/base/src/format.c"
    "${lib}/base/src/string.c"
    "${lib}/fs/src/aliases.c"
    "${lib}/fs/src/fs.c"
    "${lib}/fs/src/names.c"
    "${lib}/fs/src/path.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/nls.c"
    "${lib}/smb/src/crypto.c"
    "${lib}/smb/src/ntlm.c"
    "${lib}/smb/src/rpc.c"
    "${lib}/smb/src/samr.c"
    "${lib}/smb/src/smb1.c"
    "${lib}/smb/src/smb2.c"
    "${lib}/smb/src/smbfs.c")
target_include_directories(smb PRIVATE "${lib}/base/include" "${lib}/fs/include" "${lib}/nls/include"
                                       "${lib}/smb/include")
target_compile_options(smb PRIVATE -Wall -Wextra -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
target_compile_definitions(smb PRIVATE "MBEDTLS_CONFIG_FILE=<mbedtls/driver_config.h>")
target_link_libraries(smb PRIVATE mbedcrypto_driver)
set_target_properties(smb PROPERTIES OUTPUT_NAME SMB SUFFIX ".SYS" C_STANDARD 17)