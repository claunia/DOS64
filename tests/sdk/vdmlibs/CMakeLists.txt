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
# Builds VDMLIBS.EXE with the DOS64 SDK, as the runtime tests stage it: a check of the libraries the VDM links.

cmake_minimum_required(VERSION 3.25)
project(vdmlibs LANGUAGES C CXX)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
include("${DOS64_ROOT}/dosbox/cmake/VdmLibraries.cmake")

add_executable(vdmlibs vdmlibs.cpp)
target_link_libraries(vdmlibs PRIVATE vdm_iir vdm_speexdsp)
set_target_properties(vdmlibs PROPERTIES OUTPUT_NAME VDMLIBS SUFFIX ".EXE" CXX_STANDARD 20)