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
# Builds AVIFCHCK.EXE, which writes an AVIF image with libavif and reads it again, with the DOS64 SDK, as the runtime
# tests stage it.

cmake_minimum_required(VERSION 3.25)
project(avifcheck LANGUAGES C CXX)

find_package(libavif CONFIG REQUIRED)

add_executable(avifcheck avifcheck.c)
target_link_libraries(avifcheck PRIVATE avif)
set_target_properties(avifcheck PROPERTIES OUTPUT_NAME AVIFCHCK SUFFIX ".EXE" C_STANDARD 17)