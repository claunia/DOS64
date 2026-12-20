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
# Builds WGET.EXE with the DOS64 SDK: GNU Wget 1.25.0, from third_party/wget, with DOS64's patch, on DOS64's API
# (D111): its files, connections and TLS (tls.c) on DOS64's calls, and the portable gnulib modules of the release it
# needs, configured by hand in config.h, as GZIP's are.

cmake_minimum_required(VERSION 3.25)
project(wget LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/wget")
set(DIRECTORIES lib src)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/wget")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB wget_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${wget_patches} "${SOURCE}/UPSTREAM.md")

# The headers gnulib's configure makes from its templates, made the same way: getopt's, for getopt_long(), and
# byteswap.h, for the hashes, which the SDK's C library lack.
set(GUARD_PREFIX GL)
set(HAVE_GETOPT_H 0)
set(HAVE_SYS_CDEFS_H 0)
set(INCLUDE_NEXT include_next)
set(NEXT_GETOPT_H "<getopt.h>")
set(PRAGMA_SYSTEM_HEADER "")
set(PRAGMA_COLUMNS "")
set(generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
configure_file("${DESTINATION}/lib/getopt.in.h" "${generated}/getopt.h" @ONLY)
configure_file("${DESTINATION}/lib/getopt-cdefs.in.h" "${generated}/getopt-cdefs.h" @ONLY)
configure_file("${DESTINATION}/lib/byteswap.in.h" "${generated}/byteswap.h" COPYONLY)

# Wget's sources, as its Makefile.am lists them for this configuration, and the portable gnulib modules they call.
set(sources build_info connect convert cookies css_ css-url exits ftp ftp-basic ftp-ls ftp-opie hash host hsts
            html-parse html-url http init log main netrc progress ptimer recur res retr spider url utils warc)
list(TRANSFORM sources PREPEND "${DESTINATION}/src/")
set(gnulib base32 basename basename-lgpl c-ctype c-strcasecmp c-strncasecmp dirname dirname-lgpl exitfail getdelim
           getline getopt getopt1 malloc/dynarray_at_failure malloc/dynarray_emplace_enlarge malloc/dynarray_finalize
           malloc/dynarray_resize md5 memrchr reallocarray regex sha1 sha1-stream sha256 strchrnul stripslash strptime
           strtok_r xmalloc xmemdup0 xstrndup)
list(TRANSFORM gnulib PREPEND "${DESTINATION}/lib/")
list(APPEND sources ${gnulib})
list(TRANSFORM sources APPEND ".c")

add_executable(wget dos64.c tls.c ${sources})
target_include_directories(wget PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/include"
                                        "${generated}" "${DESTINATION}/lib" "${DESTINATION}/src")
target_compile_definitions(wget PRIVATE HAVE_CONFIG_H)
target_link_libraries(wget PRIVATE dos64tls mbedtls mbedx509 mbedcrypto)
# HTTPS and FTPS through DOS64's TLS client and mbedTLS (D146).
target_compile_options(wget PRIVATE -w)
set_target_properties(wget PROPERTIES OUTPUT_NAME WGET SUFFIX ".EXE" C_STANDARD 23)
# gnulib's strptime.c defines its functions as K&R's, which C23 no longer takes; regex needs its GNU extensions.
set_source_files_properties("${DESTINATION}/lib/strptime.c" PROPERTIES COMPILE_OPTIONS "-std=gnu17")
set_source_files_properties("${DESTINATION}/lib/regex.c" PROPERTIES COMPILE_DEFINITIONS _GNU_SOURCE=1)