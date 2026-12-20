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
# Unit tests for libdos64's functions that make no syscall (sdk/libdos64/names.c, errors.c and pipe.c), built for the
# host, where pipe.c's C11 threads are the host's.

add_library(dos64_names STATIC "${PROJECT_SOURCE_DIR}/sdk/libdos64/names.c"
                               "${PROJECT_SOURCE_DIR}/sdk/libdos64/arguments.c"
                               "${PROJECT_SOURCE_DIR}/sdk/libdos64/errors.c"
                               "${PROJECT_SOURCE_DIR}/sdk/libdos64/pipe.c")
target_include_directories(dos64_names PUBLIC "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                              "${PROJECT_SOURCE_DIR}/kernel/include")

dos64_add_unit_test(libdos64_tests SOURCES arguments_tests.cpp errors_tests.cpp names_tests.cpp pipe_tests.cpp
                    LIBRARIES dos64_names)