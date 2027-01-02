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
# SSH2TEST.EXE, which talks SSH, SFTP and SCP to a server with the SDK's LIBSSH2 package.

cmake_minimum_required(VERSION 3.25)
project(ssh2test LANGUAGES C)

find_package(Libssh2 CONFIG REQUIRED)

add_executable(ssh2test ssh2test.c)
target_compile_options(ssh2test PRIVATE -Wall -Wextra)
target_link_libraries(ssh2test PRIVATE Libssh2::libssh2)
set_target_properties(ssh2test PROPERTIES OUTPUT_NAME SSH2TEST SUFFIX ".EXE" C_STANDARD 17)