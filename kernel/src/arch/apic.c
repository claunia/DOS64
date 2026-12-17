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
 * @file apic.c
 * @brief Local APIC and I/O APIC.
 *
 * Both are used in xAPIC mode through uncached memory mappings.
 */

#include "arch/apic.h"
#include "acpi/acpi.h"
#include "arch/cpu.h"
#include "core/kernel.h"
#include "core/log.h"
#include "mm/vmm.h"

#define MSR_APIC_BASE     0x1B
#define APIC_BASE_ENABLE  (1ULL << 11)
#define APIC_BASE_X2APIC  (1ULL << 10)
#define X2APIC_MSR_BASE   0x800        ///< x2APIC MSRs: 800h plus the xAPIC offset divided by 16.
#define LAPIC_ICR_LOW     0x300
#define LAPIC_ICR_HIGH    0x310
#define LAPIC_ICR_PENDING (1U << 12)
#define LAPIC_ID          0x020
#define LAPIC_VERSION     0x030
#define LAPIC_TPR         0x080
#define LAPIC_EOI         0x0B0
#define LAPIC_SPURIOUS    0x0F0
#define LAPIC_LVT_LINT0   0x350
#define LAPIC_LVT_LINT1   0x360
#define LAPIC_LVT_ERROR   0x370
#define LAPIC_MASKED      (1U << 16)
#define LAPIC_SOFT_ENABLE (1U << 8)

#define IOAPIC_SELECT       0x00
#define IOAPIC_WINDOW       0x10
#define IOAPIC_VERSION      0x01
#define IOAPIC_REDIRECTION  0x10
#define IOAPIC_DELIVERY_SMI 2  ///< Delivery mode, bits 8-10 of a redirection entry.

typedef struct
{
    volatile uint32_t *registers;
    uint32_t           gsi_base;
    uint32_t           inputs;
} ioapic;

static volatile uint8_t *lapic;
static ioapic            ioapics[ACPI_MAX_IOAPICS];
static uint32_t          ioapic_count;

/// The firmware left the local APIC in x2APIC mode, where its registers are MSRs; it stays in it, as in Linux (D083).
static bool x2apic;

uint32_t lapic_read(uint32_t reg)
{
    if(x2apic) return (uint32_t)rdmsr(X2APIC_MSR_BASE + (reg >> 4));

    return *(volatile uint32_t *)(lapic + reg);
}

void lapic_write(uint32_t reg, uint32_t value)
{
    if(x2apic)
        wrmsr(X2APIC_MSR_BASE + (reg >> 4), value);
    else
        *(volatile uint32_t *)(lapic + reg) = value;
}

uint32_t lapic_id(void) { return x2apic ? lapic_read(LAPIC_ID) : lapic_read(LAPIC_ID) >> 24; }

void lapic_send_ipi(uint32_t command)
{
    // In x2APIC mode the command register is one 64-bit MSR, and has no delivery status to wait for.
    if(x2apic)
    {
        wrmsr(X2APIC_MSR_BASE + (LAPIC_ICR_LOW >> 4), command);
        return;
    }

    lapic_write(LAPIC_ICR_HIGH, 0);
    lapic_write(LAPIC_ICR_LOW, command);

    for(int i = 0; i < 100000 && (lapic_read(LAPIC_ICR_LOW) & LAPIC_ICR_PENDING); i++) cpu_pause();
}

void lapic_end_of_interrupt(void) { lapic_write(LAPIC_EOI, 0); }

static uint32_t ioapic_read(const ioapic *io, uint32_t reg)
{
    io->registers[IOAPIC_SELECT / 4] = reg;

    return io->registers[IOAPIC_WINDOW / 4];
}

static void ioapic_write(const ioapic *io, uint32_t reg, uint32_t value)
{
    io->registers[IOAPIC_SELECT / 4] = reg;
    io->registers[IOAPIC_WINDOW / 4] = value;
}

/**
 * Whether the firmware set I/O APIC input @p input to deliver an SMI: such an input is one of the firmware's own SMI
 * sources and is left as it is, as Linux does. A real AMD machine with AMI firmware stopped handling SMIs once DOS64
 * masked all inputs, so ACPI mode, S5 and the firmware's ResetSystem all failed.
 */
static bool delivers_smi(const ioapic *io, uint32_t input)
{ return ((ioapic_read(io, IOAPIC_REDIRECTION + input * 2) >> 8) & 7) == IOAPIC_DELIVERY_SMI; }

static const ioapic *ioapic_for(uint32_t gsi)
{
    for(uint32_t i = 0; i < ioapic_count; i++)
        if(gsi >= ioapics[i].gsi_base && gsi < ioapics[i].gsi_base + ioapics[i].inputs) return &ioapics[i];

    return NULL;
}

bool apic_init(uint8_t spurious_vector)
{
    uint32_t a, b, c, d;

    cpuid(1, 0, &a, &b, &c, &d);

    if(!(d & (1U << 9)) || !acpi_info.has_madt || !acpi_info.ioapic_count)
    {
        klog("apic", "no APIC%s", acpi_info.has_madt ? "" : " described by ACPI");
        return false;
    }

    uint64_t base = rdmsr(MSR_APIC_BASE);

    // The rest of the MSR is kept, the BSP flag above all: AMD processors let it be cleared, and the firmware's SMM
    // code then finds no bootstrap processor and stops handling SMIs, and with them ACPI mode, S5 and ResetSystem
    // (D083). x2APIC mode is kept too, as Linux does.
    x2apic = (base & (APIC_BASE_X2APIC | APIC_BASE_ENABLE)) == (APIC_BASE_X2APIC | APIC_BASE_ENABLE);
    klog("apic", "APIC base MSR %llx", (unsigned long long)base);

    if(!x2apic)
    {
        lapic = vmm_map_device(acpi_info.lapic_address, 4096, VMM_WRITE | VMM_UNCACHED);

        if(!lapic) return false;

        wrmsr(MSR_APIC_BASE, (base & 0xFFFULL) | APIC_BASE_ENABLE | (acpi_info.lapic_address & 0xFFFFFFF000ULL));
    }
    smi_step("the APIC base MSR");

    lapic_write(LAPIC_TPR, 0);
    smi_step("the task priority");
    lapic_write(LAPIC_LVT_LINT0, LAPIC_MASKED);
    smi_step("masking LINT0");
    lapic_write(LAPIC_LVT_LINT1, LAPIC_MASKED);
    smi_step("masking LINT1");
    lapic_write(LAPIC_LVT_ERROR, LAPIC_MASKED);
    lapic_write(LAPIC_TIMER_LVT, LAPIC_MASKED);
    smi_step("masking the error and timer LVTs");
    lapic_write(LAPIC_SPURIOUS, LAPIC_SOFT_ENABLE | spurious_vector);
    smi_step("enabling the local APIC");

    for(uint32_t i = 0; i < acpi_info.ioapic_count; i++)
    {
        ioapic *io = &ioapics[ioapic_count];

        io->registers = vmm_map_device(acpi_info.ioapics[i].address, 4096, VMM_WRITE | VMM_UNCACHED);

        if(!io->registers) continue;

        io->gsi_base = acpi_info.ioapics[i].gsi_base;
        io->inputs   = ((ioapic_read(io, IOAPIC_VERSION) >> 16) & 0xFF) + 1;
        ioapic_count++;

        for(uint32_t input = 0; input < io->inputs; input++)
        {
            if(delivers_smi(io, input))
            {
                klog("apic", "I/O APIC %u: interrupt %u delivers an SMI, left to the firmware", acpi_info.ioapics[i].id,
                     io->gsi_base + input);
                continue;
            }

            ioapic_write(io, IOAPIC_REDIRECTION + input * 2, LAPIC_MASKED);
            ioapic_write(io, IOAPIC_REDIRECTION + input * 2 + 1, 0);
        }

        klog("apic", "I/O APIC %u: interrupts %u to %u", acpi_info.ioapics[i].id, io->gsi_base,
             io->gsi_base + io->inputs - 1);
        smi_step("masking an I/O APIC");
    }

    klog("apic", "local APIC %u, version %x, enabled in %s mode", lapic_id(), lapic_read(LAPIC_VERSION) & 0xFF,
         x2apic ? "x2APIC" : "xAPIC");

    return ioapic_count > 0;
}

bool ioapic_route(uint32_t gsi, uint8_t vector, bool active_low, bool level_triggered)
{
    const ioapic *io = ioapic_for(gsi);

    if(!io) return false;

    uint32_t input = gsi - io->gsi_base;

    if(delivers_smi(io, input)) return false;

    uint32_t low = vector | (active_low ? 1U << 13 : 0) | (level_triggered ? 1U << 15 : 0);
    uint32_t id  = lapic_id();

    ioapic_write(io, IOAPIC_REDIRECTION + input * 2 + 1, id << 24);
    ioapic_write(io, IOAPIC_REDIRECTION + input * 2, low);

    return true;
}

void ioapic_set_masked(uint32_t gsi, bool masked)
{
    const ioapic *io = ioapic_for(gsi);

    if(!io) return;

    if(delivers_smi(io, gsi - io->gsi_base)) return;

    uint32_t reg   = IOAPIC_REDIRECTION + (gsi - io->gsi_base) * 2;
    uint32_t value = ioapic_read(io, reg);

    ioapic_write(io, reg, masked ? value | LAPIC_MASKED : value & ~LAPIC_MASKED);
}