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
# Unit tests for the NET program's Wi-Fi words and lists (apps/net/wifi.c) and its names of network drives
# (apps/net/netname.c), built for the host from NET's own sources, and of the edits of NET.CFG that NET JOIN /SAVE and
# NET FORGET make with lib/wificfg.

set(net "${PROJECT_SOURCE_DIR}/apps/net")

set(wificfg "${PROJECT_SOURCE_DIR}/lib/wificfg")

dos64_add_unit_test(netcmd_tests SOURCES netname_tests.cpp saved_tests.cpp wifi_tests.cpp "${net}/netname.c"
                                         "${net}/wifi.c" "${wificfg}/src/edit.c" "${wificfg}/src/line.c"
                    LIBRARIES dos64_base)
target_include_directories(netcmd_tests PRIVATE "${net}" "${wificfg}/include" "${PROJECT_SOURCE_DIR}/kernel/include")