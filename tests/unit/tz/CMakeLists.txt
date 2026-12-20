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
# Tests of the kernel's time zones (kernel/src/core/tz.c), built for the host, against TZif files that zic, built from
# third_party/tz, makes of IANA's database at build time.

set(kernel "${PROJECT_SOURCE_DIR}/kernel/src")
set(tz "${PROJECT_SOURCE_DIR}/third_party/tz")
set(zones "${CMAKE_CURRENT_BINARY_DIR}/zoneinfo")

add_custom_command(OUTPUT "${zones}/Europe/Madrid"
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "${zones}"
    COMMAND $<TARGET_FILE:zic> -b slim -d "${zones}" africa antarctica asia australasia europe northamerica
            southamerica etcetera backward
    WORKING_DIRECTORY "${tz}"
    DEPENDS zic "${tz}/europe" "${tz}/northamerica"
    COMMENT "Compiling IANA's zones for the tests"
    VERBATIM)
add_custom_target(tz_test_zones DEPENDS "${zones}/Europe/Madrid")

dos64_add_unit_test(tz_tests SOURCES tz_tests.cpp "${kernel}/core/tz.c" LIBRARIES dos64_base)
target_include_directories(tz_tests PRIVATE "${kernel}")
target_compile_definitions(tz_tests PRIVATE DOS64_TEST_ZONES="${zones}")
add_dependencies(tz_tests tz_test_zones)