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
# Builds FTP.EXE with the DOS64 SDK, with TLS through libdos64tls and mbedTLS.

cmake_minimum_required(VERSION 3.25)
project(ftp LANGUAGES C)

add_executable(ftp ftp.c protocol.c)
target_link_libraries(ftp PRIVATE dos64tls mbedtls mbedx509 mbedcrypto)
target_compile_options(ftp PRIVATE -Wall -Wextra)
set_target_properties(ftp PROPERTIES OUTPUT_NAME FTP SUFFIX ".EXE" C_STANDARD 17)