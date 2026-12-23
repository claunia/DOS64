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
# Hardware drivers. Built-in drivers are compiled into the kernel image; loadable .SYS drivers come later.

target_include_directories(kernel PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_sources(kernel PRIVATE bluetooth/bluetooth.c bluetooth/connection.c bluetooth/devices.c bluetooth/hci.c
    bluetooth/vendor.c bluetooth/vendorid.c bluetooth/iso.c bluetooth/isodata.c
    bluetooth/keys.c bluetooth/l2cap.c bluetooth/lepair.c bluetooth/security.c bluetooth/smp.c
    bluetooth/att.c bluetooth/gatt.c bluetooth/hidp.c bluetooth/hogp.c bluetooth/sdp.c bluetooth/hidhost.c
    bluetooth/hidsession.c bluetooth/listen.c bluetooth/reconnect.c bluetooth/sdpserver.c bluetooth/sonypad.c
    bluetooth/rfcomm.c bluetooth/rfcommlink.c bluetooth/sco.c
    storage/ahci.c storage/ahci_port.c storage/fdc.c storage/nvme.c
    usb/bluetooth.c usb/ehci.c usb/gamepad.c usb/hid.c usb/hub.c usb/iso.c usb/loadable.c usb/ohci.c usb/quirks.c
    usb/storage.c usb/tablet.c usb/uas.c usb/uas_iu.c usb/uhci.c usb/usb.c usb/xboxpad.c usb/xhci.c)
# DOS64 being found, and the pairings devices start (D387).
target_sources(kernel PRIVATE bluetooth/visible.c bluetooth/discover.c bluetooth/leresp.c)
# Bluetooth for loadable drivers (D378).
target_sources(kernel PRIVATE bluetooth/export.c)
target_link_libraries(kernel PRIVATE dos64_usb)

# Bluetooth's pairing cryptography (D371), the only file of the layer that includes mbedTLS, built with the kernel's
# configuration of it, the 802.11 layer's (net/CMakeLists.txt), whose library has the modules it calls: AES, CMAC,
# SHA-256's HMAC and P-256.
set(kernel_mbedtls "${PROJECT_SOURCE_DIR}/third_party/mbedtls")
add_library(dos64_bluetooth_crypto STATIC bluetooth/smpcrypto.c)
target_include_directories(dos64_bluetooth_crypto PRIVATE "${PROJECT_SOURCE_DIR}/net/wifi/mbedtls/include"
                                                          "${PROJECT_SOURCE_DIR}/net/wifi/mbedtls"
                                                          "${kernel_mbedtls}/include")
target_compile_definitions(dos64_bluetooth_crypto PRIVATE "MBEDTLS_CONFIG_FILE=\"config.h\"")
target_link_libraries(dos64_bluetooth_crypto PRIVATE dos64_base)
dos64_target_no_simd(dos64_bluetooth_crypto)
target_link_libraries(kernel PRIVATE dos64_bluetooth_crypto)

# A test build's Bluetooth self test (D370): the kernel connects to the device named and logs what it gets.
set(DOS64_BLUETOOTH_SELFTEST "" CACHE STRING
    "Bluetooth self test's device: BR:, LE: or LER: and its address, most significant byte first; empty for none")

if(DOS64_BLUETOOTH_SELFTEST)
    target_sources(kernel PRIVATE bluetooth/selftest.c)
    set_source_files_properties(bluetooth/bluetooth.c bluetooth/selftest.c TARGET_DIRECTORY kernel
        PROPERTIES COMPILE_DEFINITIONS "DOS64_BLUETOOTH_SELFTEST=\"${DOS64_BLUETOOTH_SELFTEST}\"")
endif()

# The USB mass storage driver's quirks table, from Linux's lists of unusual devices.
find_program(DOS64_PYTHON NAMES python3 REQUIRED)
set(usb_quirks_lists "${PROJECT_SOURCE_DIR}/third_party/linux-usb-storage")

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/usb_quirks.inc"
    COMMAND "${DOS64_PYTHON}" -I "${PROJECT_SOURCE_DIR}/tools/usb/mkquirks.py"
            --output "${CMAKE_CURRENT_BINARY_DIR}/usb_quirks.inc" "${usb_quirks_lists}/unusual_devs.h"
    DEPENDS "${PROJECT_SOURCE_DIR}/tools/usb/mkquirks.py" "${usb_quirks_lists}/unusual_devs.h"
            "${usb_quirks_lists}/unusual_uas.h"
    COMMENT "Generating the USB mass storage quirks table"
    VERBATIM)
add_custom_target(dos64_usb_quirks DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/usb_quirks.inc")
add_dependencies(kernel dos64_usb_quirks)
target_include_directories(kernel PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")