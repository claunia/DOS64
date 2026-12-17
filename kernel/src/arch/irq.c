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
 * @file irq.c
 * @brief Hardware interrupt routing.
 */

#include "arch/irq.h"
#include "acpi/acpi.h"
#include "arch/apic.h"
#include "arch/pic.h"
#include "core/kernel.h"
#include "core/log.h"

static bool use_apic;

/** Spurious APIC interrupts must not be acknowledged. */
static void spurious(interrupt_frame *frame) { (void)frame; }

void irq_init(void)
{
    // Even with the APICs, the PICs must be moved off the exception vectors and masked.
    pic_init(IRQ_ISA_BASE);
    smi_step("pic_init");

    use_apic = apic_init(IRQ_VECTOR_SPURIOUS);
    idt_set_handler(IRQ_VECTOR_SPURIOUS, spurious);

    klog("irq", "interrupts through the %s", use_apic ? "APICs" : "8259 PICs");
}

bool irq_uses_apic(void) { return use_apic; }

bool irq_install_isa(uint8_t irq, interrupt_handler handler)
{
    if(irq > 15) return false;

    idt_set_handler(IRQ_ISA_BASE + irq, handler);

    if(!use_apic)
    {
        pic_set_masked(irq, 0);
        return true;
    }

    // ISA interrupts are edge triggered and active high unless an override says otherwise.
    uint32_t gsi        = irq;
    bool     active_low = false;
    bool     level      = false;

    for(uint32_t i = 0; i < acpi_info.override_count; i++)
    {
        const acpi_override *o = &acpi_info.overrides[i];

        if(o->irq != irq) continue;

        gsi        = o->gsi;
        active_low = (o->flags & 3) == 3;
        level      = ((o->flags >> 2) & 3) == 3;
    }

    return ioapic_route(gsi, IRQ_ISA_BASE + irq, active_low, level);
}

void irq_remove_isa(uint8_t irq)
{
    if(irq > 15) return;

    if(!use_apic)
        pic_set_masked(irq, 1);
    else
    {
        uint32_t gsi = irq;

        for(uint32_t i = 0; i < acpi_info.override_count; i++)
            if(acpi_info.overrides[i].irq == irq) gsi = acpi_info.overrides[i].gsi;

        ioapic_set_masked(gsi, true);
    }

    idt_set_handler(IRQ_ISA_BASE + irq, NULL);
}

void irq_end_of_interrupt(uint64_t vector)
{
    if(vector == IRQ_VECTOR_SPURIOUS) return;

    if(use_apic)
        lapic_end_of_interrupt();
    else if(vector >= IRQ_ISA_BASE && vector < IRQ_ISA_BASE + 16)
        pic_end_of_interrupt((uint8_t)(vector - IRQ_ISA_BASE));
}