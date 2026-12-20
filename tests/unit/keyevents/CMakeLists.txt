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
# Unit tests for the kernel's queue of key events (kernel/src/console/keyevents.c), built for the host.

set(kernel "${PROJECT_SOURCE_DIR}/kernel/src")

dos64_add_unit_test(keyevents_tests SOURCES keyevents_tests.cpp "${kernel}/console/keyevents.c" LIBRARIES dos64_base)
target_include_directories(keyevents_tests PRIVATE "${kernel}" "${PROJECT_SOURCE_DIR}/kernel/include")