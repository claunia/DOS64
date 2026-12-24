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
# Builds RESVTEST.SYS with the DOS64 SDK, as the runtime tests stage it: a driver that connects to a server from
# reserved ports, with dos64k_tcp_connect_reserved(), for the server to see where its connections come from.

cmake_minimum_required(VERSION 3.25)
project(resvtest LANGUAGES C)

add_library(resvtest MODULE resvtest.c)
target_compile_options(resvtest PRIVATE -Wall -Wextra -mgeneral-regs-only)
set_target_properties(resvtest PROPERTIES OUTPUT_NAME RESVTEST SUFFIX ".SYS" C_STANDARD 17)