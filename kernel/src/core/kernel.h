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
 * @file kernel.h
 * @brief State shared across the kernel.
 */

#ifndef DOS64_KERNEL_CORE_KERNEL_H
#define DOS64_KERNEL_CORE_KERNEL_H

#include <bootinfo.h>

/// The boot information from the loader, in the direct map.
extern const dos64_boot_info *boot_info;

/// Virtual address of physical address 0 in the direct map.
#define DIRECT_MAP_BASE 0xFFFF800000000000ULL

/** Diagnostics: logs the SMIs received and the AMD FCH's SMI state after start-up step @p step. */
void smi_step(const char *step);

/** Returns the direct map address of a physical address. */
static inline void *phys_to_virt(uint64_t physical) { return (void *)(physical + DIRECT_MAP_BASE); }

/** Returns the physical address of a direct map address. */
static inline uint64_t virt_to_phys(const void *virtual_) { return (uint64_t)virtual_ - DIRECT_MAP_BASE; }

#endif  // DOS64_KERNEL_CORE_KERNEL_H