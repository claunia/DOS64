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
# Unit tests of USBAUDIO.SYS, built from the driver's own uac.c: USB Audio Class 1 and 2 descriptors (QEMU's usb-audio,
# a headset, a UAC 2 speaker), the rates chosen, the samples converted, feedback and volumes.

set(usbaudio "${PROJECT_SOURCE_DIR}/drivers/audio/usbaudio")

dos64_add_unit_test(usbaudio_tests SOURCES uac_tests.cpp "${usbaudio}/uac.c")
target_include_directories(usbaudio_tests PRIVATE "${usbaudio}")