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
#
# Builds DPMS.EXE with the DOS64 SDK, and with it lib/vdmini.

cmake_minimum_required(VERSION 3.25)
project(dpms LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(dpms dpms.c "${lib}/vdmini/src/vdmini.c" "${lib}/vdmini/src/file.c")
target_include_directories(dpms PRIVATE "${lib}/vdmini/include")
target_compile_options(dpms PRIVATE -Wall -Wextra)
set_target_properties(dpms PROPERTIES OUTPUT_NAME DPMS SUFFIX ".EXE" C_STANDARD 17)