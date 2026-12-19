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
# Builds EXE2BIN.EXE, ported from Open Watcom's EXE2BIN, with the DOS64 SDK. It is under the Open Watcom license, and
# links nothing of DOS64's but the SDK's runtime.

cmake_minimum_required(VERSION 3.25)
project(exe2bin LANGUAGES C)

add_executable(exe2bin exe2bin.c)
target_compile_options(exe2bin PRIVATE -Wall -Wextra)
set_target_properties(exe2bin PROPERTIES OUTPUT_NAME EXE2BIN SUFFIX ".EXE" C_STANDARD 17)