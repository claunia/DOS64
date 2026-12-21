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
target_sources(kernel PRIVATE storage/ahci.c storage/fdc.c storage/nvme.c
    usb/ehci.c usb/hid.c usb/hub.c usb/loadable.c usb/ohci.c usb/storage.c usb/uas.c usb/uas_iu.c usb/uhci.c usb/usb.c
    usb/xhci.c)
target_link_libraries(kernel PRIVATE dos64_usb)