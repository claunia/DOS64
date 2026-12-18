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
# Builds SERVER.EXE, the SMB server, with the DOS64 SDK: its sources, lib/shell's INI writer, lib/smb's hashes and
# NTLM, and mbedTLS's primitives.

cmake_minimum_required(VERSION 3.25)
project(server LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(server auth.c config.c files.c main.c rpc.c smb2.c "${lib}/base/src/string.c" "${lib}/shell/src/ini.c"
                      "${lib}/smb/src/crypto.c" "${lib}/smb/src/ntlm.c")
target_include_directories(server PRIVATE "${lib}/base/include" "${lib}/shell/include" "${lib}/smb/include")
target_link_libraries(server PRIVATE mbedcrypto)
target_compile_options(server PRIVATE -Wall -Wextra)
set_target_properties(server PROPERTIES OUTPUT_NAME SERVER SUFFIX ".EXE" C_STANDARD 17)