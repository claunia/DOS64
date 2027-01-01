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
# Builds VORBISTEST.EXE with the DOS64 SDK, as the runtime tests stage it.

cmake_minimum_required(VERSION 3.25)
project(vorbistest LANGUAGES C)

find_package(Vorbis CONFIG REQUIRED)

add_executable(vorbistest vorbistest.c)
target_compile_options(vorbistest PRIVATE -Wall -Wextra)
target_link_libraries(vorbistest PRIVATE Vorbis::vorbisenc Vorbis::vorbisfile m)
set_target_properties(vorbistest PROPERTIES OUTPUT_NAME VORBISTEST SUFFIX ".EXE" C_STANDARD 17)