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
# Builds ATTRIB.EXE with the DOS64 SDK, with lib/shell's attribute changes and wildcards, which COMMAND.COM's ATTRIB
# uses too.

cmake_minimum_required(VERSION 3.25)
project(attrib LANGUAGES C)

set(shell_library "${CMAKE_CURRENT_SOURCE_DIR}/../../lib/shell")

set(nls_library "${CMAKE_CURRENT_SOURCE_DIR}/../../lib/nls")

add_executable(attrib attrib.c "${shell_library}/src/attrib.c" "${shell_library}/src/encoding.c"
    "${shell_library}/src/listing.c" "${shell_library}/src/select.c" "${nls_library}/src/codepages.c"
    "${nls_library}/src/dbcs.c" "${nls_library}/src/dbcsfile.c" "${nls_library}/src/nls.c")
target_include_directories(attrib PRIVATE "${shell_library}/include" "${nls_library}/include")
target_compile_options(attrib PRIVATE -Wall -Wextra)
set_target_properties(attrib PROPERTIES OUTPUT_NAME ATTRIB SUFFIX ".EXE" C_STANDARD 17)