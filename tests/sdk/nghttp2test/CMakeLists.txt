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
# NGHTTP2.EXE, which speaks HTTP/2 to itself on DOS64 with the SDK's LIBNGHTTP2 package.

cmake_minimum_required(VERSION 3.25)
project(nghttp2test LANGUAGES C)

find_package(nghttp2 CONFIG REQUIRED)

add_executable(nghttp2test nghttp2test.c)
target_compile_options(nghttp2test PRIVATE -Wall -Wextra)
target_link_libraries(nghttp2test PRIVATE nghttp2::nghttp2_static)
set_target_properties(nghttp2test PROPERTIES OUTPUT_NAME NGHTTP2 SUFFIX ".EXE" C_STANDARD 17)