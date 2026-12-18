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
# Unit tests for the mouse's state and PS/2 packets (kernel/src/dev/mouse_state.c, ps2_packet.c), built for the host.

set(kernel "${PROJECT_SOURCE_DIR}/kernel/src")

dos64_add_unit_test(mouse_tests SOURCES mouse_tests.cpp ps2_tests.cpp "${kernel}/dev/mouse_state.c"
                                        "${kernel}/dev/ps2_packet.c")
target_include_directories(mouse_tests PRIVATE "${kernel}")