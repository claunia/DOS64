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
 * @file smp.c
 * @brief Parks the other processors in a halt loop of the kernel's own.
 *
 * DOS64 runs on one processor. The others are left by the firmware in a loop of its own, which can live in the boot
 * services memory the kernel takes back and overwrites. A processor running whatever is there then never answers a
 * System Management Interrupt, and firmware that waits for every processor to enter SMM (to switch into ACPI mode, for
 * \_PTS, for ResetSystem) waits for ever. So, as Linux starts them all, the kernel starts each one (INIT, then two
 * Startup IPIs) in a few bytes of real mode code in the first megabyte, which the memory manager never hands out:
 * count the processor in, then halt with interrupts off, for ever. An SMI wakes a halted processor and returns it to
 * the halt.
 */

#include <base/string.h>

#include "acpi/acpi.h"
#include "arch/apic.h"
#include "arch/smp.h"
#include "core/kernel.h"
#include "core/log.h"
#include "dev/hpet.h"
#include "mm/pmm.h"

#define LAPIC_ICR_LOW  0x300
#define LAPIC_ICR_HIGH 0x310

#define ICR_INIT         (5U << 8)
#define ICR_STARTUP      (6U << 8)
#define ICR_ASSERT       (1U << 14)
#define ICR_PENDING      (1U << 12)
#define ICR_ALL_BUT_SELF (3U << 18)
#define COUNTER_OFFSET   0x20

/**
 * The real mode code, at offset 0 of its page (CS is the page's paragraph, IP 0):
 *   cli
 *   lock inc word cs:[COUNTER_OFFSET]
 * halt:
 *   hlt
 *   jmp halt
 */
static const uint8_t park_code[] = {0xFA, 0xF0, 0x2E, 0xFF, 0x06, COUNTER_OFFSET, 0x00, 0xF4, 0xEB, 0xFD};

/** A free page of RAM in the first megabyte, not page 0; 0 when there is none. */
static uint64_t low_page(void)
{
    const dos64_memory_region *map = (const dos64_memory_region *)boot_info->memory_map_virtual;

    for(uint32_t i = 0; i < boot_info->memory_map_count; i++)
    {
        if(map[i].type != DOS64_MEMORY_USABLE && map[i].type != DOS64_MEMORY_RECLAIMABLE) continue;

        uint64_t start = (map[i].base + PAGE_SIZE - 1) & ~(uint64_t)(PAGE_SIZE - 1);
        uint64_t end   = map[i].base + map[i].pages * PAGE_SIZE;

        if(start < PAGE_SIZE) start = PAGE_SIZE;

        // The highest page of the region below 1 MiB, away from page 0 and the real mode interrupt vectors.
        if(end > 0x100000) end = 0x100000;
        if(start + PAGE_SIZE <= end) return end - PAGE_SIZE;
    }

    return 0;
}

static void send_ipi(uint32_t command)
{
    lapic_write(LAPIC_ICR_HIGH, 0);
    lapic_write(LAPIC_ICR_LOW, ICR_ALL_BUT_SELF | command);

    for(int i = 0; i < 1000 && (lapic_read(LAPIC_ICR_LOW) & ICR_PENDING); i++) hpet_delay_us(10);
}

void smp_park_others(void)
{
    if(acpi_info.cpu_count < 2 || !hpet_available()) return;

    uint64_t page = low_page();

    if(!page)
    {
        klog("smp", "no free page in the first megabyte: the other processors stay where the firmware left them");
        return;
    }

    uint8_t           *code    = phys_to_virt(page);
    volatile uint16_t *counter = (volatile uint16_t *)(code + COUNTER_OFFSET);

    base_memcpy(code, park_code, sizeof(park_code));
    *counter = 0;

    // INIT, 10 ms, then a Startup IPI twice, 200 us apart, as the MultiProcessor Specification has it.
    send_ipi(ICR_INIT | ICR_ASSERT);
    hpet_delay_us(10000);

    for(int i = 0; i < 2; i++)
    {
        send_ipi(ICR_STARTUP | (uint32_t)(page >> 12));
        hpet_delay_us(200);
    }

    for(int i = 0; i < 100 && *counter < acpi_info.cpu_count - 1; i++) hpet_delay_us(1000);

    klog("smp", "%u of %u other processors parked at %llx", *counter, acpi_info.cpu_count - 1,
         (unsigned long long)page);
}