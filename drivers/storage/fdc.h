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
 * @file fdc.h
 * @brief The PC floppy disk controller at 3F0h and its drives.
 */

#ifndef DOS64_DRIVERS_STORAGE_FDC_H
#define DOS64_DRIVERS_STORAGE_FDC_H

/** Finds the floppy drives CMOS lists, and the controller, and registers a block device for each drive. */
void fdc_init(void);

#endif  // DOS64_DRIVERS_STORAGE_FDC_H