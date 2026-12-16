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
 * @file hpet.c
 * @brief High Precision Event Timer.
 */

#include "dev/hpet.h"
#include "acpi/acpi.h"
#include "arch/cpu.h"
#include "core/log.h"
#include "mm/vmm.h"

#define HPET_CAPABILITIES 0x000
#define HPET_CONFIG       0x010
#define HPET_COUNTER      0x0F0
#define HPET_ENABLE       1

static volatile uint8_t *hpet;
static uint64_t          period_fs;  ///< Femtoseconds per counter tick.

static uint64_t read64(uint32_t reg) { return *(volatile uint64_t *)(hpet + reg); }

static void write64(uint32_t reg, uint64_t value) { *(volatile uint64_t *)(hpet + reg) = value; }

bool hpet_init(void)
{
    if(!acpi_info.hpet_address) return false;

    hpet = vmm_map_device(acpi_info.hpet_address, 1024, VMM_WRITE | VMM_UNCACHED);

    if(!hpet) return false;

    period_fs = read64(HPET_CAPABILITIES) >> 32;

    // The specification limits the period to 100 ns.
    if(!period_fs || period_fs > 100000000)
    {
        hpet = NULL;
        return false;
    }

    write64(HPET_CONFIG, read64(HPET_CONFIG) | HPET_ENABLE);
    klog("timer", "HPET at %llu kHz", (unsigned long long)(1000000000000ULL / period_fs));

    return true;
}

bool hpet_available(void) { return hpet != NULL; }

uint64_t hpet_microseconds(void) { return hpet_available() ? read64(HPET_COUNTER) / (1000000000ULL / period_fs) : 0; }

void hpet_delay_us(uint64_t microseconds)
{
    uint64_t start = read64(HPET_COUNTER);
    uint64_t ticks = microseconds * 1000000000ULL / period_fs;

    while(read64(HPET_COUNTER) - start < ticks) cpu_pause();
}