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
# Tests of mkpkg's package definitions, built from the tool's own source.

dos64_add_unit_test(mkpkg_tests
                    SOURCES definition_tests.cpp index_tests.cpp install_tests.cpp symbols_tests.cpp
                            "${PROJECT_SOURCE_DIR}/tools/mkpkg/definition.c" "${PROJECT_SOURCE_DIR}/tools/mkpkg/index.c"
                            "${PROJECT_SOURCE_DIR}/tools/mkpkg/install.c"
                            "${PROJECT_SOURCE_DIR}/tools/mkpkg/symbols.c"
                    LIBRARIES dos64_pkg)
target_include_directories(mkpkg_tests PRIVATE "${PROJECT_SOURCE_DIR}/tools/mkpkg")
target_compile_definitions(mkpkg_tests PRIVATE DOS64_SOURCE_DIR="${PROJECT_SOURCE_DIR}")