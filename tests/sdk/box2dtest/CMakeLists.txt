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
# BOX2DTEST.EXE, which simulates on DOS64 with the SDK's BOX2D package, and BOX2DSUITE.EXE, Box2D's own unit tests,
# with the code they share with its samples, against the same library.

cmake_minimum_required(VERSION 3.25)
project(box2dtest LANGUAGES C)

find_package(box2d CONFIG REQUIRED)

add_executable(box2dtest box2dtest.c)
target_compile_options(box2dtest PRIVATE -Wall -Wextra)
target_link_libraries(box2dtest PRIVATE box2d::box2d)
set_target_properties(box2dtest PROPERTIES OUTPUT_NAME BOX2D SUFFIX ".EXE" C_STANDARD 17)

# The tests reach into the library: they take its private headers from the release, which DOS64's patch leaves as they
# are.
get_filename_component(box2d "${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/box2d" ABSOLUTE)
file(GLOB tests "${box2d}/test/test_*.c")
add_executable(box2dsuite "${box2d}/test/main.c" ${tests} "${box2d}/shared/benchmarks.c"
               "${box2d}/shared/determinism.c" "${box2d}/shared/human.c" "${box2d}/shared/utils.c")
target_include_directories(box2dsuite PRIVATE "${box2d}/src" "${box2d}/shared")
# As the library is: fused multiply-adds would change the results that the determinism test compares.
target_compile_options(box2dsuite PRIVATE -ffp-contract=off)
target_link_libraries(box2dsuite PRIVATE box2d::box2d)
set_target_properties(box2dsuite PROPERTIES OUTPUT_NAME B2SUITE SUFFIX ".EXE" C_STANDARD 17)