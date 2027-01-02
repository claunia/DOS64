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
# find_package(dr_libs CONFIG): dr_libs::dr_libs, its headers and the math library they need.

if(NOT TARGET dr_libs::dr_libs)
    add_library(dr_libs::dr_libs INTERFACE IMPORTED)
    get_filename_component(dr_libs_prefix "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
    set_target_properties(dr_libs::dr_libs PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${dr_libs_prefix}/include"
                          INTERFACE_LINK_LIBRARIES m)
endif()