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
# Builds XML2TEST.EXE with the DOS64 SDK, as the runtime tests stage it.

cmake_minimum_required(VERSION 3.25)
project(xml2test LANGUAGES C)

# CMake's own module, as LIB-CMAKE of tests/lemu/sdk-libraries tries libxml2's package.
find_package(LibXml2 MODULE REQUIRED)

add_executable(xml2test xml2test.c)
target_compile_options(xml2test PRIVATE -Wall -Wextra)
target_link_libraries(xml2test PRIVATE LibXml2::LibXml2)
set_target_properties(xml2test PROPERTIES OUTPUT_NAME XML2TEST SUFFIX ".EXE" C_STANDARD 17)