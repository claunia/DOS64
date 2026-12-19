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
# Unit tests for MAXVIEW's drawing and its menus, windows and fields (apps/maxview/gfx.c, ui.c), built for the host.

dos64_add_unit_test(maxview_tests SOURCES gfx_tests.cpp ui_tests.cpp "${PROJECT_SOURCE_DIR}/apps/maxview/gfx.c"
                    "${PROJECT_SOURCE_DIR}/apps/maxview/ui.c")
target_include_directories(maxview_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/maxview")