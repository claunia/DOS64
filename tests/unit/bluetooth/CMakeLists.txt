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
# Unit tests for the kernel's Bluetooth layer (drivers/bluetooth), built for the host from its own sources: HCI's
# commands, packets put together, the events of inquiry, LE scanning, remote names and connections, and L2CAP; SMP's
# commands and pairing methods, the pairing cryptography against the specification's sample data, with the host's
# mbedTLS, and BLUETOOTH.INI; LE pairing as the central and as the peripheral, paired with each other; what DOS64 says
# of itself while it can be found; RFCOMM's frames and multiplexer; the decisions of paired devices coming back; HID's
# protocol clients, a BR/EDR HID session's states, and Sony's pads' reports; LE's isochronous channels' ISO data.

set(bluetooth "${PROJECT_SOURCE_DIR}/drivers/bluetooth")

dos64_add_unit_test(bluetooth_tests SOURCES hci_tests.cpp devices_tests.cpp l2cap_tests.cpp keys_tests.cpp
                                            smp_tests.cpp smpcrypto_tests.cpp lepair_tests.cpp reconnect_tests.cpp
                                            isodata_tests.cpp "${bluetooth}/isodata.c"
                                            rfcomm_tests.cpp "${bluetooth}/rfcomm.c"
                                            leresp_tests.cpp discover_tests.cpp
                                            "${bluetooth}/hci.c" "${bluetooth}/devices.c" "${bluetooth}/l2cap.c"
                                            "${bluetooth}/keys.c" "${bluetooth}/smp.c" "${bluetooth}/smpcrypto.c"
                                            "${bluetooth}/lepair.c" "${bluetooth}/reconnect.c"
                                            "${bluetooth}/leresp.c" "${bluetooth}/discover.c"
                                    LIBRARIES dos64_base dos64_mbedtls_full)
dos64_add_unit_test(bluetooth_profile_tests SOURCES sdp_tests.cpp att_tests.cpp gatt_tests.cpp hidp_tests.cpp
                                                    hogp_tests.cpp hidsession_tests.cpp sonypad_tests.cpp
                                                    "${bluetooth}/sdp.c" "${bluetooth}/att.c" "${bluetooth}/gatt.c"
                                                    "${bluetooth}/hidp.c" "${bluetooth}/hogp.c"
                                                    "${bluetooth}/hidsession.c" "${bluetooth}/sonypad.c"
                                                    LIBRARIES dos64_usb)
target_include_directories(bluetooth_profile_tests PRIVATE "${bluetooth}")
target_include_directories(bluetooth_tests PRIVATE "${bluetooth}" "${PROJECT_SOURCE_DIR}/kernel/include")