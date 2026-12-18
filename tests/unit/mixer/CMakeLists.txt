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
# Tests of MIXER.EXE's settings and of the VDM's in VDM.INI, built from its own sources.

set(mixer "${PROJECT_SOURCE_DIR}/apps/mixer")

dos64_add_unit_test(mixer_tests
    SOURCES settings_tests.cpp vdm_tests.cpp "${mixer}/settings.c" "${mixer}/vdm.c"
    LIBRARIES dos64_shell)
target_include_directories(mixer_tests PRIVATE "${mixer}")