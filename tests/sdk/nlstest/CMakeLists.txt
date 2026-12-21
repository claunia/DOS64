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
# Builds NLSTEST.EXE with the DOS64 SDK: the national language support functions of <dos64/dos64.h>.

cmake_minimum_required(VERSION 3.25)
project(nlstest LANGUAGES C)

add_executable(nlstest nlstest.c)
target_compile_options(nlstest PRIVATE -Wall -Wextra)
set_target_properties(nlstest PROPERTIES OUTPUT_NAME NLSTEST SUFFIX ".EXE" C_STANDARD 17)