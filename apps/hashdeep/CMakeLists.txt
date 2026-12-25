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
# Builds MD5DEEP.EXE with the DOS64 SDK: DOS64's own md5deep and hashdeep (D258), MD5, SHA-1 and SHA-256 from mbedTLS,
# and XXH64 from xxHash, third_party/xxhash. SHA1DEEP, SHA256DEEP and XXHDEEP are its copies.

cmake_minimum_required(VERSION 3.25)
project(hashdeep LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(xxhash "${DOS64_ROOT}/third_party/xxhash")

set(lib "${DOS64_ROOT}/lib")

add_executable(hashdeep main.c hashes.c known.c "${xxhash}/xxhash.c" "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/dbcs.c" "${lib}/nls/src/dbcsfile.c" "${lib}/nls/src/nls.c" "${lib}/shell/src/encoding.c"
    "${lib}/shell/src/listing.c")
target_include_directories(hashdeep PRIVATE "${xxhash}" "${lib}/nls/include" "${lib}/shell/include")
target_link_libraries(hashdeep PRIVATE mbedcrypto)
target_compile_options(hashdeep PRIVATE -Wall -Wextra)
set_source_files_properties("${xxhash}/xxhash.c" PROPERTIES COMPILE_OPTIONS "-w")
set_target_properties(hashdeep PROPERTIES OUTPUT_NAME MD5DEEP SUFFIX ".EXE" C_STANDARD 17)