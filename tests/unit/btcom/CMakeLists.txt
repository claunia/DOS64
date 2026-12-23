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
# Unit tests of BTCOM.SYS, Bluetooth's serial ports, built from the driver's own pure sources: line settings as RPN,
# modem lines as MSC, the Serial Port record, the ports' buffering, flow control and connections, and the command line.

set(btcom "${PROJECT_SOURCE_DIR}/drivers/bluetooth/btcom")
set(bluetooth "${PROJECT_SOURCE_DIR}/drivers/bluetooth")
set(kernel "${PROJECT_SOURCE_DIR}/kernel")

dos64_add_unit_test(btcom_tests SOURCES spp_tests.cpp port_tests.cpp config_tests.cpp "${btcom}/spp.c"
                                        "${btcom}/port.c" "${btcom}/config.c" "${bluetooth}/sdp.c"
                                        "${kernel}/src/dev/uart.c")
target_include_directories(btcom_tests PRIVATE "${btcom}" "${bluetooth}" "${kernel}/src" "${kernel}/include")