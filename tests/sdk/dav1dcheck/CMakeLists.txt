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
# Builds DAV1DCHK.EXE, which decodes AV1 streams with dav1d, with the DOS64 SDK, as the runtime tests stage it.

cmake_minimum_required(VERSION 3.25)
project(dav1dcheck LANGUAGES C)

find_package(dav1d CONFIG REQUIRED)

add_executable(dav1dcheck dav1dcheck.c)
target_link_libraries(dav1dcheck PRIVATE dav1d::dav1d)
set_target_properties(dav1dcheck PROPERTIES OUTPUT_NAME DAV1DCHK SUFFIX ".EXE" C_STANDARD 17)