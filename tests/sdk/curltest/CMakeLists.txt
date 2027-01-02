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
# CURL.EXE's name is the application's: this is CURLTEST.EXE, which transfers files with the SDK's LIBCURL package.

cmake_minimum_required(VERSION 3.25)
project(curltest LANGUAGES C)

find_package(CURL CONFIG REQUIRED)

add_executable(curltest curltest.c)
target_compile_options(curltest PRIVATE -Wall -Wextra)
target_link_libraries(curltest PRIVATE CURL::libcurl)
set_target_properties(curltest PROPERTIES OUTPUT_NAME CURLTEST SUFFIX ".EXE" C_STANDARD 17)