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
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
#
# Tests of rsc2srs, the GEM .RSC to .SRS converter, run as a subprocess on .RSC files.

dos64_add_unit_test(rsc2srs_tests
                    SOURCES rsc2srs_tests.cpp)
target_compile_definitions(rsc2srs_tests PRIVATE
                           RSC2SRS_PATH="$<TARGET_FILE:rsc2srs>"
                           SRSC_PATH="$<TARGET_FILE:srsc>")
add_dependencies(rsc2srs_tests rsc2srs srsc)
