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
# Unit tests for BLUETOOTH's words and lists (apps/bluetooth/words.c), built for the host from its own source.

set(bluetooth "${PROJECT_SOURCE_DIR}/apps/bluetooth")

dos64_add_unit_test(btcmd_tests SOURCES words_tests.cpp "${bluetooth}/words.c")
target_include_directories(btcmd_tests PRIVATE "${bluetooth}" "${PROJECT_SOURCE_DIR}/kernel/include")