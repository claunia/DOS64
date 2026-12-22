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
# Unit tests for the joysticks' calibration (kernel/src/dev/joystick_calibration.c) and the Xbox controllers'
# protocols (drivers/usb/xboxpad.c), and for JOYSTICK.EXE's JOYSTICK.INI (apps/joystick/settings.c), built for the host.

set(kernel "${PROJECT_SOURCE_DIR}/kernel/src")

set(usb_drivers "${PROJECT_SOURCE_DIR}/drivers/usb")

dos64_add_unit_test(joystick_tests SOURCES calibration_tests.cpp xbox_tests.cpp "${kernel}/dev/joystick_calibration.c"
                                           "${usb_drivers}/xboxpad.c")
target_include_directories(joystick_tests PRIVATE "${kernel}" "${usb_drivers}" "${PROJECT_SOURCE_DIR}/kernel/include")

# JOYSTICK.EXE's JOYSTICK.INI and calibrations, built from its own sources.
set(joystick "${PROJECT_SOURCE_DIR}/apps/joystick")

dos64_add_unit_test(joystick_ini_tests SOURCES ini_tests.cpp "${joystick}/settings.c" LIBRARIES dos64_shell)
target_include_directories(joystick_ini_tests PRIVATE "${joystick}" "${PROJECT_SOURCE_DIR}/kernel/include")