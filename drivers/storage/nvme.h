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
 * @file nvme.h
 * @brief NVM Express controllers: each namespace is a disk.
 */

#ifndef DOS64_DRIVERS_STORAGE_NVME_H
#define DOS64_DRIVERS_STORAGE_NVME_H

/** Finds every NVMe controller and registers a block device for each of their active namespaces. */
void nvme_init(void);

/** Tells every controller the system is going off, so they write their caches and save their state. */
void nvme_shutdown(void);

#endif  // DOS64_DRIVERS_STORAGE_NVME_H