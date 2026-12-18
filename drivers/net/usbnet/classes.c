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
 * @file classes.c
 * @brief USBNET.SYS: the USB network classes, CDC-ECM, CDC-NCM and RNDIS.
 *
 * The common part (usbnet.c) drives them; this file says that USBNET.SYS takes them, and neither iPhones, which
 * IPHETH.SYS takes, nor any vendor's chip, which the vendors' modules take (ASIX.SYS, AX88179.SYS, RTL8152.SYS).
 */

#include "usbnet.h"

const char dos64_link_name[] = "USBNET";

const struct usbnet_module usbnet_module = {
    .classes = true,
    .chips   = NULL,
    .waiting = "USB CDC-ECM, CDC-NCM and RNDIS network devices",
};