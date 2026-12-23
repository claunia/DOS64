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
# Unit tests for the debug registers' values of a debugged program's watchpoints (kernel/src/arch/watch.c), built for
# the host.

set(kernel "${PROJECT_SOURCE_DIR}/kernel")

dos64_add_unit_test(watch_tests SOURCES watch_tests.cpp "${kernel}/src/arch/watch.c")
target_include_directories(watch_tests PRIVATE "${kernel}/src" "${kernel}/include")