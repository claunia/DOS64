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
# Builds PCRETEST.EXE with the DOS64 SDK, and PCREJIT.EXE, PCRE2's own test of its just-in-time compiler, as the runtime
# tests stage them.

cmake_minimum_required(VERSION 3.25)
project(pcretest LANGUAGES C)

find_package(PCRE2 CONFIG REQUIRED)

add_executable(pcretest pcretest.c)
target_compile_options(pcretest PRIVATE -Wall -Wextra)
target_link_libraries(pcretest PRIVATE PCRE2::8BIT PCRE2::32BIT)
set_target_properties(pcretest PROPERTIES OUTPUT_NAME PCRETEST SUFFIX ".EXE" C_STANDARD 17)

add_executable(pcrejit ../../../third_party/pcre2/src/pcre2_jit_test.c)
target_compile_definitions(pcrejit PRIVATE SUPPORT_PCRE2_8 SUPPORT_PCRE2_32 SUPPORT_UNICODE)
target_link_libraries(pcrejit PRIVATE PCRE2::8BIT PCRE2::32BIT)
set_target_properties(pcrejit PROPERTIES OUTPUT_NAME PCREJIT SUFFIX ".EXE")