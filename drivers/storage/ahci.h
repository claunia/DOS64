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
 * @file ahci.h
 * @brief AHCI SATA controllers: hard disks and ATAPI CD/DVD drives.
 */

#ifndef DOS64_DRIVERS_STORAGE_AHCI_H
#define DOS64_DRIVERS_STORAGE_AHCI_H

/** Finds every AHCI controller and registers a block device for each disk and CD/DVD drive on them. */
void ahci_init(void);

#endif  // DOS64_DRIVERS_STORAGE_AHCI_H