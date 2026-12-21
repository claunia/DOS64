// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file ipheth.c
 * @brief IPHETH.SYS: iPhones' USB tethering, through Apple's own USB Ethernet interface (FF/FD/01).
 *
 * The common part (usbnet.c) drives the interface, from what Linux's ipheth driver shows of the protocol (D138); this
 * file says that IPHETH.SYS takes iPhones and nothing else, and their management interface, where it speaks usbmux
 * (iphone.c). An iPhone passes frames only once a computer it trusts has opened a lockdown session with it.
 */

#include "usbnet.h"

const char dos64_link_name[] = "IPHETH";

/** Apple's own USB Ethernet interface, for INSTALLHW (D175). */
static const dos64_usb_class_match classes[] = {
    {0xFF, 0xFD, 0x01, 0}
};

DOS64_DRIVER_HWIDS(DOS64_HWIDS_USB_CLASS, classes);

const struct usbnet_module usbnet_module = {
    .apple                 = true,
    .waiting               = "iPhones' USB tethering (Personal Hotspot)",
    .management_probe      = iphone_probe,
    .management_disconnect = iphone_disconnect,
    .abi                   = 14,
    .load                  = iphone_add_device,
};