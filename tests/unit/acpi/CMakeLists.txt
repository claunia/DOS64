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
# Unit tests for the kernel's AML interpreter (kernel/src/acpi/aml), built for the host. The test tables are compiled
# from ASL with iasl, from the ACPI Component Architecture, at build time; tests that need a table iasl could not build
# are skipped.

find_program(DOS64_IASL iasl)

set(DOS64_ACPI_TABLES "${CMAKE_CURRENT_BINARY_DIR}/tables")
set(acpi_tables)

if(DOS64_IASL)
    foreach(table floppy interp power serial)
        set(source "${CMAKE_CURRENT_SOURCE_DIR}/asl/${table}.asl")

        # -of keeps constant expressions, so that the interpreter evaluates them.
        add_custom_command(OUTPUT "${DOS64_ACPI_TABLES}/${table}.aml"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${DOS64_ACPI_TABLES}"
            COMMAND "${DOS64_IASL}" -of -vi -vr -vs -p "${DOS64_ACPI_TABLES}/${table}" "${source}"
            DEPENDS "${source}"
            COMMENT "Compiling ${table}.asl"
            VERBATIM)
        list(APPEND acpi_tables "${DOS64_ACPI_TABLES}/${table}.aml")
    endforeach()
else()
    message(WARNING "iasl was not found: the AML interpreter tests that need compiled tables are skipped")
endif()

add_custom_target(acpi_test_tables DEPENDS ${acpi_tables})

set(kernel "${PROJECT_SOURCE_DIR}/kernel/src")
set(aml "${kernel}/acpi/aml")

dos64_add_unit_test(acpi_tests
    SOURCES
        floppy_tests.cpp
        interp_tests.cpp
        power_tests.cpp
        qemu_tests.cpp
        resource_tests.cpp
        serial_tests.cpp
        "${aml}/field.c"
        "${aml}/floppy.c"
        "${aml}/interp.c"
        "${aml}/namespace.c"
        "${aml}/object.c"
        "${aml}/power.c"
        "${aml}/resource.c"
        "${aml}/serial.c"
    LIBRARIES dos64_base)
target_include_directories(acpi_tests PRIVATE "${kernel}")
target_compile_definitions(acpi_tests PRIVATE DOS64_ACPI_TABLES="${DOS64_ACPI_TABLES}"
                                             DOS64_ACPI_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_dependencies(acpi_tests acpi_test_tables)