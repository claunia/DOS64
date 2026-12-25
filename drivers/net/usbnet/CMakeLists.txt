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
# USB network drivers on DOS64's Linux driver interface (D128): USBNET.SYS for the classes, IPHETH.SYS for iPhones,
# and a module for each vendor's family of chips (D139), all from the common part, usbnet.c.

cmake_minimum_required(VERSION 3.25)
project(usbnet LANGUAGES C)

set(linux "${CMAKE_CURRENT_SOURCE_DIR}/../linux")

# USBNET.SYS takes the USB network classes, IPHETH.SYS iPhones, and each vendor's module its chips. All link the
# common part, usbnet.c; IPHETH.SYS also iPhones' protocols, iphone.c, lockdown.c, pairing.c, plist.c,
# random.c, tls.c and usbmux.c, with the SDK's libmbedtls_driver (D288); SR9700.SYS its chip's registers and headers,
# sr9700chip.c, which the unit tests compile too.
set(ipheth ipheth,iphone,lockdown,pairing,plist,random,tls,usbmux)

foreach(module usbnet:classes ipheth:${ipheth} asix:asix ax88179:ax88179 rtl8152:rtl8152
               sr9700:sr9700,sr9700chip)
    string(REPLACE ":" ";" module "${module}")
    list(GET module 0 target)
    list(GET module 1 sources)
    string(REPLACE "," ";" sources "${sources}")
    list(TRANSFORM sources APPEND ".c")
    add_library(${target} MODULE usbnet.c ${sources} "${linux}/linux.c")
    target_include_directories(${target} PRIVATE "${linux}/include" "${linux}/../../../lib/drvargs/include")
    target_compile_options(${target} PRIVATE -Wall -Wextra -mgeneral-regs-only)
    string(TOUPPER ${target} name)
    set_target_properties(${target} PROPERTIES OUTPUT_NAME ${name} SUFFIX ".SYS" C_STANDARD 17)
endforeach()

target_compile_definitions(ipheth PRIVATE "MBEDTLS_CONFIG_FILE=<mbedtls/driver_tls_config.h>")
target_compile_options(ipheth PRIVATE -ffreestanding -mno-stack-arg-probe)
target_link_libraries(ipheth PRIVATE mbedtls_driver)