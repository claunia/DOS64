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
# lib/acpi: the ACPI Machine Language interpreter, resource templates, and floppy controller and serial port
# information.

add_library(dos64_acpi STATIC src/field.c src/floppy.c src/interp.c src/namespace.c src/object.c src/resource.c
                              src/serial.c)
target_include_directories(dos64_acpi PUBLIC include)
target_link_libraries(dos64_acpi PUBLIC dos64_base)

if(NOT DOS64_HOST)
    dos64_target_no_simd(dos64_acpi)
endif()