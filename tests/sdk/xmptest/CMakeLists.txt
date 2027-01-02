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
# Builds XMPTEST.EXE with the DOS64 SDK, as the runtime tests stage it.

cmake_minimum_required(VERSION 3.25)
project(xmptest LANGUAGES C)

find_package(libxmp CONFIG REQUIRED)

add_executable(xmptest xmptest.c)
target_compile_options(xmptest PRIVATE -Wall -Wextra)
target_link_libraries(xmptest PRIVATE libxmp::xmp_static)
set_target_properties(xmptest PROPERTIES OUTPUT_NAME XMPTEST SUFFIX ".EXE" C_STANDARD 17)