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
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
#
# srsc: Sapphire's resource compiler (D344). Built for the host, as part of DOS64's own tools, and for DOS64,
# as the project of its own in this directory, which \DEV\BIN stages as SRSC.EXE.

# As a project of its own (the DOS64 build, through the SDK's toolchain file): C17 and the DOS64 name, SRSC.EXE.
# As part of the host build it is only add_executable() below, named srsc.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.25)
    project(srsc LANGUAGES C)

    set(CMAKE_C_STANDARD 17)
    set(CMAKE_C_STANDARD_REQUIRED ON)
endif()

add_executable(srsc srsc.c)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set_target_properties(srsc PROPERTIES OUTPUT_NAME SRSC SUFFIX ".EXE")
endif()
