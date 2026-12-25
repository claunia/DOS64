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
# Unit tests for lib/sapphire.

dos64_add_unit_test(sapphire_tests SOURCES draw_tests.cpp window_tests.cpp control_tests.cpp resource_tests.cpp font_tests.cpp bitmap_font_tests.cpp LIBRARIES dos64_sapphire)
target_include_directories(sapphire_tests PRIVATE "${PROJECT_SOURCE_DIR}/lib/sapphire/src")

# The bindings' argument marshaling: host_api.c against recording host_* stubs, without lib/sapphire.
dos64_add_unit_test(host_api_tests SOURCES host_api_tests.cpp "${PROJECT_SOURCE_DIR}/apps/sapphire/host_api.c")
target_include_directories(host_api_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                           "${PROJECT_SOURCE_DIR}/apps/sapphire")
