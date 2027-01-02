# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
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
# libcurl's options on DOS64, for the SDK's LIBCURL library and for CURL.EXE (apps/curl), which are built from the
# same sources: DOS64's mbedTLS and certificates, zlib, Brotli, Zstandard and nghttp2; IPv4; no Unix sockets, threaded
# resolver, LDAP, SSH, IDN or public suffix list.

set(BUILD_SHARED_LIBS OFF CACHE BOOL "")
set(BUILD_STATIC_LIBS ON CACHE BOOL "")
set(CURL_USE_MBEDTLS ON CACHE BOOL "")
set(CURL_USE_OPENSSL OFF CACHE BOOL "")
set(CURL_ZLIB ON CACHE STRING "")
set(CURL_BROTLI ON CACHE STRING "")
set(CURL_ZSTD ON CACHE STRING "")
set(USE_NGHTTP2 ON CACHE BOOL "")
set(ENABLE_IPV6 OFF CACHE BOOL "")
set(ENABLE_UNIX_SOCKETS OFF CACHE BOOL "")
set(ENABLE_THREADED_RESOLVER OFF CACHE BOOL "")
set(CURL_USE_LIBPSL OFF CACHE BOOL "")
set(CURL_USE_LIBSSH2 OFF CACHE BOOL "")
set(CURL_DISABLE_LDAP ON CACHE BOOL "")
set(CURL_DISABLE_LDAPS ON CACHE BOOL "")
set(USE_LIBIDN2 OFF CACHE BOOL "")
# The certificates are DOS64's, which its code finds (D151, D152).
set(CURL_CA_BUNDLE none CACHE STRING "")
set(CURL_CA_PATH none CACHE STRING "")
set(BUILD_TESTING OFF CACHE BOOL "")
set(BUILD_EXAMPLES OFF CACHE BOOL "")
set(BUILD_LIBCURL_DOCS OFF CACHE BOOL "")
set(BUILD_MISC_DOCS OFF CACHE BOOL "")