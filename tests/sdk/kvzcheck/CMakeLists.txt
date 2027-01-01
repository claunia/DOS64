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
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# Builds KVZCHECK.EXE, which encodes HEVC pictures with kvazaar and decodes them with libde265, with the DOS64 SDK, as
# the runtime tests stage it.

cmake_minimum_required(VERSION 3.25)
project(kvzcheck LANGUAGES C CXX)

find_package(kvazaar CONFIG REQUIRED)
find_package(libde265 CONFIG REQUIRED)

add_executable(kvzcheck kvzcheck.c)
target_link_libraries(kvzcheck PRIVATE kvazaar::kvazaar de265)
# libde265 is written in C++.
set_target_properties(kvzcheck PROPERTIES OUTPUT_NAME KVZCHECK SUFFIX ".EXE" C_STANDARD 17 LINKER_LANGUAGE CXX)