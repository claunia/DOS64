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
# Tests of the kernel's file sharing modes and record locking, built from its own sources.

set(kernel "${PROJECT_SOURCE_DIR}/kernel/src")

dos64_add_unit_test(sharing_tests SOURCES sharing_tests.cpp locks_tests.cpp "${kernel}/proc/sharing.c"
                    "${kernel}/proc/locks.c")
target_include_directories(sharing_tests PRIVATE "${kernel}" "${PROJECT_SOURCE_DIR}/kernel/include")