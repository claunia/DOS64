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
# Builds libxml2's own tests with the DOS64 SDK, with the library from the same sources as sdk/libraries/libxml2, whose
# private header they include. They read libxml2's test and result directories, in the current one.

cmake_minimum_required(VERSION 3.25)
project(xml2suite LANGUAGES C)

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../sdk/libraries/libxml2" library EXCLUDE_FROM_ALL)
set(source "${CMAKE_CURRENT_BINARY_DIR}/library/source")

foreach(test runtest:XML2RUN testparser:XML2PARS testcatalog:XML2CAT testapi:XML2API testchar:XML2CHAR
             testdict:XML2DICT)
    string(REPLACE ":" ";" test "${test}")
    list(GET test 0 name)
    list(GET test 1 output)
    add_executable(${name} "${source}/${name}.c")
    target_link_libraries(${name} PRIVATE LibXml2)
    set_target_properties(${name} PROPERTIES OUTPUT_NAME ${output} SUFFIX ".EXE")
endforeach()