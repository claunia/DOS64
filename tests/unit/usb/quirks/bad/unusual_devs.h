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
 * @file unusual_devs.h
 * @brief A made-up list with a preprocessor line tools/usb/mkquirks.py does not follow: it must stop.
 */

// clang-format off

#pragma something
UNUSUAL_DEV(0xF001, 0x0001, 0x0000, 0x9999, "Vendor", "Product", USB_SC_DEVICE, USB_PR_DEVICE, NULL, 0),