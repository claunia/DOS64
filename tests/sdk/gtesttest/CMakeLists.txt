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
# GTEST.EXE, unit tests and mocks with the SDK's GOOGLETEST package.

cmake_minimum_required(VERSION 3.25)
project(gtesttest LANGUAGES CXX)

find_package(GTest CONFIG REQUIRED)

add_executable(gtesttest gtesttest.cpp)
target_compile_options(gtesttest PRIVATE -Wall -Wextra)
target_link_libraries(gtesttest PRIVATE GTest::gmock GTest::gtest)
set_target_properties(gtesttest PROPERTIES OUTPUT_NAME GTEST SUFFIX ".EXE" CXX_STANDARD 17)