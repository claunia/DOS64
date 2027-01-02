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
# Installs dr_libs' headers, dr_flac.h, dr_mp3.h and dr_wav.h, which upstream's build does not, with a CMake package and
# a pkg-config file. There is no library to build: a program compiles them in.

cmake_minimum_required(VERSION 3.25)
project(dr_libs LANGUAGES NONE)

set(CMAKE_INSTALL_LIBDIR lib)

install(FILES "${DR_LIBS_SOURCE}/dr_flac.h" "${DR_LIBS_SOURCE}/dr_mp3.h" "${DR_LIBS_SOURCE}/dr_wav.h"
        DESTINATION include)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/dr_libs-config.cmake" DESTINATION lib/cmake/dr_libs)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/dr_libs.pc" DESTINATION lib/pkgconfig)