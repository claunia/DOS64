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
# Builds QEMUGA.EXE, QEMU's guest agent for DOS64, with the DOS64 SDK (D401).

cmake_minimum_required(VERSION 3.25)
project(qemuga LANGUAGES C)

add_executable(qemuga main.c agent.c json.c system.c)
target_compile_options(qemuga PRIVATE -Wall -Wextra)
set_target_properties(qemuga PROPERTIES OUTPUT_NAME QEMUGA SUFFIX ".EXE" C_STANDARD 17)