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
# Builds inih's own tests with the DOS64 SDK, as its meson.build files list them: each program has the sources, built
# with its options, and writes what its baseline has. The unit tests run in inih's tests directory and the C++ ones in
# its examples directory.

cmake_minimum_required(VERSION 3.25)
project(inihsuite LANGUAGES C CXX)

get_filename_component(source "${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/inih" ABSOLUTE)

# <name> <source> [<definition>...]
function(unit_test name file)
    add_executable(${name} "${source}/ini.c" "${source}/tests/${file}")
    target_compile_definitions(${name} PRIVATE ${ARGN})
    set_target_properties(${name} PROPERTIES OUTPUT_NAME unittest_${name} SUFFIX ".EXE" C_STANDARD 17)
endfunction()

set(heap INI_USE_STACK=0)
set(short INI_MAX_LINE=20)
set(grows INI_ALLOW_REALLOC=1)
unit_test(multi unittest.c)
unit_test(multi_max_line unittest.c ${short})
unit_test(single unittest.c INI_ALLOW_MULTILINE=0)
unit_test(disallow_inline_comments unittest.c INI_ALLOW_INLINE_COMMENTS=0)
unit_test(stop_on_first_error unittest.c INI_STOP_ON_FIRST_ERROR=1)
unit_test(handler_lineno unittest.c INI_HANDLER_LINENO=1)
unit_test(string unittest_string.c ${short})
unit_test(heap unittest.c ${heap})
unit_test(heap_max_line unittest.c ${heap} ${short} INI_INITIAL_ALLOC=20)
unit_test(heap_realloc unittest.c ${heap} ${grows} INI_INITIAL_ALLOC=5)
unit_test(heap_realloc_max_line unittest.c ${heap} ${short} ${grows} INI_INITIAL_ALLOC=5)
unit_test(heap_string unittest_string.c ${heap} ${short} INI_INITIAL_ALLOC=20)
unit_test(call_handler_on_new_section unittest.c INI_CALL_HANDLER_ON_NEW_SECTION=1)
unit_test(allow_no_value unittest.c INI_ALLOW_NO_VALUE=1)
unit_test(alloc unittest_alloc.c INI_CUSTOM_ALLOCATOR=1 ${heap} ${grows} INI_INITIAL_ALLOC=12)
unit_test(file_error unittest_file_error.c)

foreach(example INIReaderExample INIReaderExampleErrors)
    add_executable(${example} "${source}/ini.c" "${source}/cpp/INIReader.cpp" "${source}/examples/${example}.cpp")
    set_target_properties(${example} PROPERTIES SUFFIX ".EXE" CXX_STANDARD 17)
endforeach()