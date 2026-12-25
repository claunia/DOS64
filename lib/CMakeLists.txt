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
# Portable freestanding libraries, built for the target and for the host.

add_subdirectory(ansi)
add_subdirectory(base)
add_subdirectory(dpmi)
add_subdirectory(drvargs)
add_subdirectory(cpi)
add_subdirectory(floppy)
add_subdirectory(fs)
add_subdirectory(kbd)
add_subdirectory(pe)
add_subdirectory(usb)
add_subdirectory(nls)
add_subdirectory(part)
add_subdirectory(undelete)
add_subdirectory(wificfg)

# These libraries use the C library, which programs built with the SDK have: the programs compile their sources, and
# the host builds them for the tests.
if(DOS64_HOST)
    add_subdirectory(copy)
    add_subdirectory(hwmatch)
    add_subdirectory(mirror)
    add_subdirectory(sapphire)
    add_subdirectory(shell)
    add_subdirectory(smb)
    add_subdirectory(pkg)
    add_subdirectory(text)
    add_subdirectory(tui)
    add_subdirectory(vdmini)
endif()

# lib/efiboot, the UEFI boot entries of SYS and SETUP, uses DOS64's system calls only: the programs compile it, and
# the host has nothing to build.