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
# Unit tests for lib/usb, with real gamepads' report descriptors (gamepads.h), for isochronous streams and the host
# controllers' isochronous descriptors, built from the drivers' own drivers/usb/iso.c, for USB Attached SCSI's IUs, from
# drivers/usb/uas_iu.c, and for the mass storage quirks, drivers/usb/quirks.c, with the table tools/usb/mkquirks.py
# makes from Linux's lists and with one it makes from the made-up lists in quirks/.

set(usb_drivers "${PROJECT_SOURCE_DIR}/drivers/usb")
find_program(DOS64_PYTHON NAMES python3 REQUIRED)

# Generates usb_quirks.inc into @p directory from the list @p list.
function(usb_quirks_table directory list)
    get_filename_component(lists "${list}" DIRECTORY)
    add_custom_command(OUTPUT "${directory}/usb_quirks.inc"
        COMMAND "${DOS64_PYTHON}" -I "${PROJECT_SOURCE_DIR}/tools/usb/mkquirks.py"
                --output "${directory}/usb_quirks.inc" "${list}"
        DEPENDS "${PROJECT_SOURCE_DIR}/tools/usb/mkquirks.py" "${list}" "${lists}/unusual_uas.h"
        COMMENT "Generating the USB mass storage quirks table of ${list}"
        VERBATIM)
endfunction()

usb_quirks_table("${CMAKE_CURRENT_BINARY_DIR}/linux"
                 "${PROJECT_SOURCE_DIR}/third_party/linux-usb-storage/unusual_devs.h")
usb_quirks_table("${CMAKE_CURRENT_BINARY_DIR}/made-up" "${CMAKE_CURRENT_SOURCE_DIR}/quirks/unusual_devs.h")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/linux" "${CMAKE_CURRENT_BINARY_DIR}/made-up")

dos64_add_unit_test(usb_tests SOURCES hid_tests.cpp hidjoy_tests.cpp hidkbd_tests.cpp iso_tests.cpp pen_tests.cpp
                                      storage_tests.cpp uas_tests.cpp usb_tests.cpp quirks_tests.cpp
                                      "${usb_drivers}/iso.c" "${usb_drivers}/uas_iu.c" "${usb_drivers}/quirks.c"
                                      "${CMAKE_CURRENT_BINARY_DIR}/linux/usb_quirks.inc" LIBRARIES dos64_usb)
target_include_directories(usb_tests PRIVATE "${usb_drivers}" "${CMAKE_CURRENT_BINARY_DIR}/linux")
target_compile_definitions(usb_tests PRIVATE USB_QUIRK_STATISTICS)

dos64_add_unit_test(usb_quirks_generator_tests SOURCES quirks_generator_tests.cpp "${usb_drivers}/quirks.c"
                                                       "${CMAKE_CURRENT_BINARY_DIR}/made-up/usb_quirks.inc"
                                                       LIBRARIES dos64_usb)
target_include_directories(usb_quirks_generator_tests PRIVATE "${usb_drivers}" "${CMAKE_CURRENT_BINARY_DIR}/made-up")
target_compile_definitions(usb_quirks_generator_tests PRIVATE USB_QUIRK_STATISTICS)

# A preprocessor line the generator does not follow stops it.
add_test(NAME usb_quirks_generator_stops
         COMMAND "${DOS64_PYTHON}" -I "${PROJECT_SOURCE_DIR}/tools/usb/mkquirks.py" --output
                 "${CMAKE_CURRENT_BINARY_DIR}/bad.inc" "${CMAKE_CURRENT_SOURCE_DIR}/quirks/bad/unusual_devs.h")
set_tests_properties(usb_quirks_generator_stops PROPERTIES WILL_FAIL TRUE)