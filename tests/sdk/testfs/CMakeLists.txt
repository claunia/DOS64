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
# Builds TESTFS.IFS with the DOS64 SDK, as the runtime tests stage it: a file system driver that reads a small volume
# format of its own, for the kernel's loading of installable file systems and its instances to be seen (D392).

cmake_minimum_required(VERSION 3.25)
project(testfs LANGUAGES C)

add_library(testfs MODULE testfs.c)
target_compile_options(testfs PRIVATE -Wall -Wextra -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
set_target_properties(testfs PROPERTIES OUTPUT_NAME TESTFS C_STANDARD 17)
dos64_fsd(testfs)