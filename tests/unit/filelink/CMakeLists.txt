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
# Tests of FILELINK's link and payloads, built from its own sources, against what DR DOS 6's FILELINK sent.

set(filelink "${PROJECT_SOURCE_DIR}/apps/filelink")

dos64_add_unit_test(filelink_tests SOURCES link_tests.cpp wire_tests.cpp rules_tests.cpp "${filelink}/link.c" "${filelink}/wire.c"
                    "${filelink}/rules.c")
target_include_directories(filelink_tests PRIVATE "${filelink}")