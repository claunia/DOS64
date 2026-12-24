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
# Unit tests for DEBUG's full-screen view (apps/debug/viewlay.c): its layout, the kinds of its command lines, its
# command line's editing and its panes' lines, and the vector registers' text of .VR and its pane (apps/debug/vregs.c),
# built for the host.

set(debug "${PROJECT_SOURCE_DIR}/apps/debug")

dos64_add_unit_test(dbgview_tests SOURCES view_tests.cpp vregs_tests.cpp "${debug}/viewlay.c" "${debug}/vregs.c")
target_include_directories(dbgview_tests PRIVATE "${debug}" "${PROJECT_SOURCE_DIR}/lib/tui/include"
                                                 "${PROJECT_SOURCE_DIR}/kernel/include")