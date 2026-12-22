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
#
# Unit tests of HDA.SYS's codecs, built from the driver's own codec.c, against codecs of real machines as Linux dumped
# them (/proc/asound/card*/codec#*): the ways chosen from the DACs to the pins and from the pins to the ADCs, what
# each widget on them is set to, and the volumes.

set(hda "${PROJECT_SOURCE_DIR}/drivers/audio/hda")

dos64_add_unit_test(hda_tests SOURCES hda_tests.cpp "${hda}/codec.c")
target_include_directories(hda_tests PRIVATE "${hda}")
target_compile_definitions(hda_tests PRIVATE HDA_CODECS="${CMAKE_CURRENT_SOURCE_DIR}/codecs")