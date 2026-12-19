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
# Tests of SYSINFO's PCI and USB names, built from its own sources, on the SYSINFO.IDS mkids.py makes from the
# databases in third_party.

set(sysinfo "${PROJECT_SOURCE_DIR}/apps/sysinfo")
set(database "${CMAKE_CURRENT_BINARY_DIR}/SYSINFO.IDS")

find_program(DOS64_PYTHON NAMES python3 REQUIRED)
add_custom_command(OUTPUT "${database}"
    COMMAND "${DOS64_PYTHON}" "${PROJECT_SOURCE_DIR}/tools/ids/mkids.py"
            --pci "${PROJECT_SOURCE_DIR}/third_party/pciids/pci.ids"
            --usb "${PROJECT_SOURCE_DIR}/third_party/usbids/usb.ids" --output "${database}"
    DEPENDS "${PROJECT_SOURCE_DIR}/tools/ids/mkids.py" "${PROJECT_SOURCE_DIR}/third_party/pciids/pci.ids"
            "${PROJECT_SOURCE_DIR}/third_party/usbids/usb.ids"
    COMMENT "Making SYSINFO.IDS for the tests"
    VERBATIM)
add_custom_target(sysinfo_test_ids DEPENDS "${database}")

dos64_add_unit_test(sysinfo_tests
    SOURCES bench_tests.cpp cpuid_tests.cpp doc_tests.cpp edid_tests.cpp identity_tests.cpp ids_tests.cpp
            smbios_tests.cpp "${sysinfo}/bench.c" "${sysinfo}/cpuid.c" "${sysinfo}/doc.c" "${sysinfo}/edid.c"
            "${sysinfo}/identity.c" "${sysinfo}/ids.c" "${sysinfo}/smbios.c")
target_include_directories(sysinfo_tests PRIVATE "${sysinfo}")
target_compile_definitions(sysinfo_tests PRIVATE DOS64_SYSINFO_IDS="${database}")
add_dependencies(sysinfo_tests sysinfo_test_ids)