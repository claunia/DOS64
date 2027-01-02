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
# UNITYT.EXE and UNITYF.EXE, unit tests with the SDK's UNITY package: plain ones and fixtures.

cmake_minimum_required(VERSION 3.25)
project(unitytest LANGUAGES C)

find_package(unity CONFIG REQUIRED)

foreach(program IN ITEMS unitytest unityfixture)
    add_executable(${program} ${program}.c)
    target_compile_options(${program} PRIVATE -Wall -Wextra)
    target_link_libraries(${program} PRIVATE unity::framework)
    set_target_properties(${program} PROPERTIES SUFFIX ".EXE" C_STANDARD 17)
endforeach()

set_target_properties(unitytest PROPERTIES OUTPUT_NAME UNITYT)
set_target_properties(unityfixture PROPERTIES OUTPUT_NAME UNITYF)