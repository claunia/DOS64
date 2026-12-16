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
 * @file ehci.h
 * @brief The EHCI (USB 2) host controller driver.
 */

#ifndef DOS64_DRIVERS_USB_EHCI_H
#define DOS64_DRIVERS_USB_EHCI_H

/**
 * Finds the EHCI controllers, takes them from the firmware, routes their ports to themselves, and enumerates the high
 * speed devices their ports have; full and low speed ones are handed to the companion controllers.
 */
void ehci_init(void);

#endif  // DOS64_DRIVERS_USB_EHCI_H