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
# Builds cJSON's own tests with the DOS64 SDK, each a program of its own, with the library from the same sources as
# sdk/libraries/cjson. They read the inputs and json-patch-tests directories of cJSON's tests, in the current one.

cmake_minimum_required(VERSION 3.25)
project(cjsonsuite LANGUAGES C)

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../sdk/libraries/cjson" library EXCLUDE_FROM_ALL)
get_filename_component(source "${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/cjson/tests" ABSOLUTE)

# Unity is built with the double checks that the tests use, as unity_config.h asks of those that include it.
add_library(unity STATIC "${source}/unity/src/unity.c")
target_compile_options(unity PRIVATE -include "${source}/unity/examples/unity_config.h")

# The names that tests/programs/CMakeLists.txt lists.
foreach(test parse_examples parse_number parse_hex4 parse_string parse_array parse_object parse_value print_string
             print_number print_array print_object print_value misc_tests parse_with_opts compare_tests cjson_add
             readme_examples minify_tests json_patch_tests old_utils_tests misc_utils_tests)
    add_executable(${test} "${source}/${test}.c")
    target_link_libraries(${test} PRIVATE unity cjson_utils cjson)
    set_target_properties(${test} PROPERTIES SUFFIX ".EXE" C_STANDARD 17)
endforeach()