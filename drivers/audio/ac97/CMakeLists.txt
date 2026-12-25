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
# AC97.SYS, Intel ICH AC'97, a loadable audio driver (D165).

cmake_minimum_required(VERSION 3.25)
project(ac97 LANGUAGES C)

add_library(ac97 MODULE ac97.c)
target_include_directories(ac97 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../../lib/drvargs/include")
target_compile_options(ac97 PRIVATE -Wall -Wextra -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
set_target_properties(ac97 PROPERTIES OUTPUT_NAME AC97 SUFFIX ".SYS" C_STANDARD 17)