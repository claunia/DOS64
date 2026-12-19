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
# Builds DISKCOPY.EXE and DISKCOMP.EXE with the DOS64 SDK, with the diskettes and disk images they share (D184).

cmake_minimum_required(VERSION 3.25)
project(diskcopy LANGUAGES C)

foreach(program diskcopy diskcomp)
    add_executable(${program} ${program}.c disk.c image.c)
    target_compile_options(${program} PRIVATE -Wall -Wextra)
    string(TOUPPER ${program} name)
    set_target_properties(${program} PROPERTIES OUTPUT_NAME ${name} SUFFIX ".EXE" C_STANDARD 17)
endforeach()