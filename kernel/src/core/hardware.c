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
 * @file hardware.c
 * @brief What loadable drivers of PCI cards get: configuration space, DMA memory, interrupts and deferred work (D128).
 *
 * Interrupts come through MSI-X or MSI on the vectors 0x70-0x7F, one per function, unless its driver asked for neither;
 * a function without either takes its INTx line where ACPI's _PRT routes it, else is polled every tick, its handler
 * called from deferred work. Timers run from deferred work too.
 */

#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include "acpi/aml.h"

#include "acpi/acpi.h"
#include "arch/apic.h"
#include "arch/cpu.h"
#include "arch/fpu.h"
#include "arch/idt.h"
#include "arch/irq.h"
#include "bus/pci.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/timer.h"
#include "mm/pmm.h"
#include "mm/vmm.h"

#define VECTOR_BASE   0x70  ///< MSI-X or MSI vectors for drivers' cards, 0x70-0x7F.
#define VECTOR_COUNT  16
#define NO_PCI        0xFFFFFFFFu
#define TIMER_COUNT   16
#define SUBSYSTEM_IDS 0x2C
#define DMA_LIMIT     0xFFFFFFFFULL

/** An interrupt a driver asked for. */
typedef struct
{
    dos64_callback handler;
    void          *context;
    uint32_t       pci;     ///< The PCI function's index, or NO_PCI.
    int64_t        gsi;     ///< A routed GSI, or -1.
    uint8_t        vector;  ///< Its own, or, for a PCI INTx line sharing a GSI, the first's on it.
    bool           intx;    ///< A PCI function's INTx line.
    bool           used;
    bool           polled;
    volatile bool  queued;  ///< Its poll waits in the deferred work queue.
} interrupt;

/** A driver's timer: free while its function is NULL and no run of it waits in the deferred work queue. */
typedef struct
{
    dos64_callback function;
    void          *context;
    uint32_t       period;
    uint64_t       next;
    volatile bool  queued;  ///< Its run waits in the deferred work queue.
} timer;

static bool      claimed[PCI_MAX_DEVICES];
static bool      no_msi[PCI_MAX_DEVICES];  ///< Its driver asked for it to be kept off MSI and MSI-X.
static interrupt interrupts[VECTOR_COUNT];
static timer     timers[TIMER_COUNT];
static bool      ticking;

/**
 * Whether the kernel's own drivers take function @p d: AHCI and NVMe controllers, USB host controllers, and the
 * serial ports whose first BAR is I/O ports. They start before any loadable driver, so these are never one's.
 */
static bool kernel_drives(uint32_t index, const pci_device *d)
{
    pci_bar bar;

    if(d->class_code == 0x01)
        return (d->subclass == 0x06 && d->prog_if == 0x01) || (d->subclass == 0x08 && d->prog_if == 0x02);

    if(d->class_code == 0x0C && d->subclass == 0x03)
        return d->prog_if == 0x00 || d->prog_if == 0x10 || d->prog_if == 0x20 || d->prog_if == 0x30;

    return d->class_code == 0x07 && d->subclass == 0x00 && pci_cached_bar(index, 0, &bar) && bar.io;
}

/** Whether a driver, loadable or the kernel's own, has function @p index. */
static bool is_claimed(uint32_t index, const pci_device *d) { return claimed[index] || kernel_drives(index, d); }

/** The GSI ISA IRQ @p irq comes on, as ACPI's interrupt source overrides route it. */
static uint32_t isa_gsi(uint32_t irq)
{
    uint32_t gsi = irq;

    for(uint32_t i = 0; i < acpi_info.override_count; i++)
        if(acpi_info.overrides[i].irq == irq) gsi = acpi_info.overrides[i].gsi;

    return gsi;
}

/** Whether an ISA IRQ that comes on @p gsi is the kernel's or a driver's. */
static bool isa_has_gsi(uint32_t gsi)
{
    for(uint32_t irq = 0; irq < 16; irq++)
        if(isa_gsi(irq) == gsi && idt_handler((uint8_t)(IRQ_ISA_BASE + irq))) return true;

    return false;
}

DOS64_KERNEL_API int dos64k_pci_get(uint32_t index, dos64_pci_info *info)
{
    const pci_device *d = pci_get(index);

    if(!d) return -DOS64_E_NO_MORE_FILES;

    uint32_t subsystem = pci_read32(d, SUBSYSTEM_IDS);

    *info = (dos64_pci_info){
        .segment             = d->segment,
        .bus                 = d->bus,
        .device              = d->device,
        .function            = d->function,
        .class_code          = d->class_code,
        .subclass            = d->subclass,
        .prog_if             = d->prog_if,
        .vendor_id           = d->vendor_id,
        .device_id           = d->device_id,
        .subsystem_vendor_id = (uint16_t)subsystem,
        .subsystem_id        = (uint16_t)(subsystem >> 16),
        .revision            = d->revision,
        .claimed             = is_claimed(index, d),
    };

    return 0;
}

DOS64_KERNEL_API bool dos64k_pci_claim(uint32_t index)
{
    const pci_device *d = pci_get(index);

    if(!d || is_claimed(index, d)) return false;

    claimed[index] = true;
    return true;
}

DOS64_KERNEL_API uint32_t dos64k_pci_read(uint32_t index, uint16_t offset, unsigned bytes)
{
    const pci_device *d = pci_get(index);

    if(!d) return 0xFFFFFFFF;

    switch(bytes)
    {
        case 1:
            return pci_read8(d, offset);
        case 2:
            return pci_read16(d, offset);
        default:
            return pci_read32(d, offset);
    }
}

DOS64_KERNEL_API void dos64k_pci_write(uint32_t index, uint16_t offset, unsigned bytes, uint32_t value)
{
    const pci_device *d = pci_get(index);

    if(!d) return;

    // A byte or a word goes into the double word around it, without clearing the status bits beside it.
    if(bytes == 1)
        pci_write8(d, offset, (uint8_t)value);
    else if(bytes == 2)
        pci_write16(d, offset, (uint16_t)value);
    else
        pci_write32(d, offset, value);
}

DOS64_KERNEL_API bool dos64k_pci_bar(uint32_t index, uint32_t bar, uint64_t *address, uint64_t *size, bool *io)
{
    pci_bar b;

    // As the scan sized it, before any driver started: sizing it again would stop a device at work for a moment. The
    // upper half of a 64-bit BAR has no range of its own.
    if(!pci_cached_bar(index, bar, &b)) return false;

    *address = b.address;
    *size    = b.size;
    *io      = b.io;
    return true;
}

DOS64_KERNEL_API void dos64k_pci_enable(uint32_t index)
{
    const pci_device *d = pci_get(index);

    if(d) pci_enable(d);
}

/** Each handler on the vector: one, or every PCI function whose INTx line shares a GSI. */
static void dispatch(interrupt_frame *frame)
{
    for(uint32_t n = 0; n < VECTOR_COUNT; n++)
    {
        interrupt *i = &interrupts[n];

        if(i->used && i->handler && i->vector == frame->vector) i->handler(i->context);
    }
}

/** Runs a polled interrupt's handler, outside the tick. */
static void run_polled(void *argument)
{
    interrupt *i = argument;

    i->queued = false;

    if(i->used && i->polled) i->handler(i->context);
}

static void run_timer(void *argument)
{
    timer   *t     = argument;
    uint64_t flags = cpu_save_flags_and_disable();

    // Read together, so an interrupt that removes the timer and adds another cannot mix the two.
    dos64_callback function = t->function;
    void          *context  = t->context;

    t->queued = false;
    cpu_restore_flags(flags);

    if(function) function(context);
}

static void tick(uint64_t ticks)
{
    for(uint32_t n = 0; n < VECTOR_COUNT; n++)
    {
        interrupt *i = &interrupts[n];

        if(i->used && i->polled && !i->queued)
        {
            i->queued = true;

            if(!work_defer(run_polled, i)) i->queued = false;
        }
    }

    for(uint32_t n = 0; n < TIMER_COUNT; n++)
    {
        timer *t = &timers[n];

        if(t->function && !t->queued && ticks >= t->next)
        {
            t->next   = ticks + t->period;
            t->queued = true;

            if(!work_defer(run_timer, t)) t->queued = false;
        }
    }
}

/** Hooks tick() on the timer's tick, once: false when the timer has no room for it, and nothing would fire. */
static bool start_ticking(void)
{
    if(!ticking) ticking = timer_on_tick(tick);

    return ticking;
}

/** A free place in the pool of drivers' vectors, or -1. */
static int free_vector(void)
{
    for(int n = 0; n < VECTOR_COUNT; n++)
    {
        bool taken = interrupts[n].used;

        // A place whose vector INTx lines still share is not free, though its first holder went.
        for(int m = 0; m < VECTOR_COUNT && !taken; m++)
            taken = interrupts[m].used && interrupts[m].vector == VECTOR_BASE + n;

        if(!taken) return n;
    }

    return -1;
}

DOS64_KERNEL_API int dos64k_pci_interrupt(uint32_t index, dos64_callback handler, void *context)
{
    const pci_device *d = pci_get(index);

    if(!d || !handler) return -DOS64_E_INVALID_PARAMETER;

    // A function is a driver's that claimed it, and has one handler: a second would take another vector and leave the
    // first's.
    if(!claimed[index]) return -DOS64_E_ACCESS_DENIED;

    for(uint32_t n = 0; n < VECTOR_COUNT; n++)
        if(interrupts[n].used && interrupts[n].pci == index) return -DOS64_E_ACCESS_DENIED;

    int free = free_vector();

    if(free < 0) return -DOS64_E_NOT_READY;

    interrupt *i      = &interrupts[free];
    uint8_t    vector = (uint8_t)(VECTOR_BASE + free);

    *i = (interrupt){handler, context, index, -1, vector, false, true, false, false};
    idt_set_handler(vector, dispatch);

    // MSI-X or MSI, unless the driver asked for neither, as for a device that does not get them right.
    if(no_msi[index])
    {
        pci_disable_msi(d);
        klog("pci", "%02x:%02x.%x: MSI and MSI-X left off, as its driver asked", d->bus, d->device, d->function);
    }
    else if(pci_enable_msix(d, 0, vector))
        return 2;
    else if(pci_enable_msi(d, vector))
        return 1;

    // The INTx line, where ACPI's _PRT routes it: level triggered, and shared with other functions' on its GSI.
    uint32_t gsi;
    bool     level, active_low;

    // A GSI that an ISA IRQ of the kernel or of a driver comes on is theirs: the function is polled instead.
    if(irq_uses_apic() && pci_intx_route(d, &gsi, &level, &active_low) && !isa_has_gsi(gsi))
    {
        const interrupt *sharer = NULL;

        for(uint32_t n = 0; n < VECTOR_COUNT && !sharer; n++)
            if(interrupts[n].used && interrupts[n].intx && interrupts[n].gsi == (int64_t)gsi) sharer = &interrupts[n];

        bool routed = sharer != NULL;

        if(sharer)
            i->vector = sharer->vector;
        else
            routed = ioapic_route(gsi, vector, active_low, level);

        if(routed)
        {
            klog("pci", "%02x:%02x.%x: INTx on GSI %u, %s triggered, active %s, vector %02x%s", d->bus, d->device,
                 d->function, gsi, level ? "level" : "edge", active_low ? "low" : "high", i->vector,
                 sharer ? ", shared" : "");
            i->gsi  = gsi;
            i->intx = true;
            pci_write16(d, PCI_COMMAND, pci_read16(d, PCI_COMMAND) & ~PCI_COMMAND_NO_INTERRUPTS);
            return 3;
        }
    }

    // Polled, with no interrupt to be had: the INTx line is kept quiet. Polling needs the tick, without which nothing
    // would call the handler.
    pci_write16(d, PCI_COMMAND, pci_read16(d, PCI_COMMAND) | PCI_COMMAND_NO_INTERRUPTS);

    if(!start_ticking())
    {
        i->used = false;
        return -DOS64_E_NOT_READY;
    }

    i->polled = true;
    return 0;
}

DOS64_KERNEL_API bool dos64k_pci_no_msi(uint32_t index)
{
    if(!pci_get(index) || !claimed[index]) return false;

    no_msi[index] = true;
    return true;
}

DOS64_KERNEL_API void dos64k_pci_interrupt_free(uint32_t index)
{
    for(uint32_t n = 0; n < VECTOR_COUNT; n++)
        if(interrupts[n].used && interrupts[n].pci == index)
        {
            const pci_device *d     = pci_get(index);
            uint64_t          flags = cpu_save_flags_and_disable();
            int64_t           gsi   = interrupts[n].intx ? interrupts[n].gsi : -1;

            // The function is kept from interrupting: its INTx line off, then its MSI and MSI-X.
            pci_write16(d, PCI_COMMAND, pci_read16(d, PCI_COMMAND) | PCI_COMMAND_NO_INTERRUPTS);
            pci_disable_msi(d);

            interrupts[n].used    = false;
            interrupts[n].handler = NULL;

            // The last INTx line on a GSI masks it.
            for(uint32_t m = 0; m < VECTOR_COUNT && gsi >= 0; m++)
                if(interrupts[m].used && interrupts[m].intx && interrupts[m].gsi == gsi) gsi = -1;

            if(gsi >= 0) ioapic_set_masked((uint32_t)gsi, true);

            cpu_restore_flags(flags);
        }
}

DOS64_KERNEL_API int dos64k_vector_interrupt(dos64_callback handler, void *context)
{
    if(!handler) return -DOS64_E_INVALID_PARAMETER;

    int n = free_vector();

    if(n < 0) return -DOS64_E_NOT_READY;

    interrupts[n] = (interrupt){handler, context, NO_PCI, -1, (uint8_t)(VECTOR_BASE + n), false, true, false, false};
    idt_set_handler((uint8_t)(VECTOR_BASE + n), dispatch);
    return VECTOR_BASE + n;
}

DOS64_KERNEL_API void dos64k_vector_interrupt_free(int vector)
{
    uint32_t n = (uint32_t)(vector - VECTOR_BASE);

    if(n >= VECTOR_COUNT || !interrupts[n].used || interrupts[n].pci != NO_PCI || interrupts[n].gsi >= 0) return;

    uint64_t flags = cpu_save_flags_and_disable();

    interrupts[n].used    = false;
    interrupts[n].handler = NULL;
    cpu_restore_flags(flags);
}

DOS64_KERNEL_API int dos64k_gsi_interrupt(uint32_t gsi, bool level, bool active_low, dos64_callback handler,
                                          void *context)
{
    if(!handler) return -DOS64_E_INVALID_PARAMETER;

    // Through the I/O APIC only: with the 8259s there are no GSIs past the ISA IRQs.
    if(!irq_uses_apic()) return -DOS64_E_NOT_READY;

    for(int n = 0; n < VECTOR_COUNT; n++)
        if(interrupts[n].used && interrupts[n].gsi == (int64_t)gsi) return -DOS64_E_ACCESS_DENIED;  // INTx's too.

    // The GSI of an ISA IRQ that the kernel or a driver took, as the overrides route it, is theirs.
    if(isa_has_gsi(gsi)) return -DOS64_E_ACCESS_DENIED;

    int n = free_vector();

    if(n < 0) return -DOS64_E_NOT_READY;

    interrupts[n] = (interrupt){handler, context, NO_PCI, gsi, (uint8_t)(VECTOR_BASE + n), false, true, false, false};
    idt_set_handler((uint8_t)(VECTOR_BASE + n), dispatch);

    if(ioapic_route(gsi, (uint8_t)(VECTOR_BASE + n), active_low, level)) return 0;

    interrupts[n].used = false;
    idt_set_handler((uint8_t)(VECTOR_BASE + n), NULL);
    return -DOS64_E_NOT_READY;
}

DOS64_KERNEL_API void dos64k_gsi_interrupt_free(uint32_t gsi)
{
    for(int n = 0; n < VECTOR_COUNT; n++)
        if(interrupts[n].used && !interrupts[n].intx && interrupts[n].gsi == (int64_t)gsi)
        {
            ioapic_set_masked(gsi, true);

            uint64_t flags = cpu_save_flags_and_disable();

            interrupts[n].used    = false;
            interrupts[n].handler = NULL;
            cpu_restore_flags(flags);
        }
}

/// ISA interrupts that drivers asked for.
static struct
{
    dos64_callback handler;
    void          *context;
} isa[16];

static void isa_dispatch(interrupt_frame *frame)
{
    unsigned irq = (unsigned)(frame->vector - IRQ_ISA_BASE) & 15;

    if(isa[irq].handler) isa[irq].handler(isa[irq].context);
}

DOS64_KERNEL_API int dos64k_isa_interrupt(uint32_t irq, dos64_callback handler, void *context)
{
    // IRQ 2 is the cascade; one with a handler is the kernel's or another driver's.
    if(irq > 15 || irq == 2 || !handler) return -DOS64_E_INVALID_PARAMETER;

    if(isa[irq].handler || idt_handler((uint8_t)(IRQ_ISA_BASE + irq))) return -DOS64_E_ACCESS_DENIED;

    // So is its GSI, as the overrides route it, when a driver took that through the I/O APIC, or a PCI INTx line.
    for(int n = 0; n < VECTOR_COUNT && irq_uses_apic(); n++)
        if(interrupts[n].used && interrupts[n].gsi == (int64_t)isa_gsi(irq)) return -DOS64_E_ACCESS_DENIED;

    isa[irq].handler = handler;
    isa[irq].context = context;

    if(irq_install_isa((uint8_t)irq, isa_dispatch)) return 0;

    isa[irq].handler = NULL;
    idt_set_handler((uint8_t)(IRQ_ISA_BASE + irq), NULL);
    return -DOS64_E_NOT_READY;
}

DOS64_KERNEL_API void dos64k_isa_interrupt_free(uint32_t irq)
{
    if(irq > 15 || !isa[irq].handler) return;

    irq_remove_isa((uint8_t)irq);

    uint64_t flags = cpu_save_flags_and_disable();

    isa[irq].handler = NULL;
    cpu_restore_flags(flags);
}

/**
 * Takes a memory range or an interrupt of a device's _CRS. An IRQ descriptor gives an ISA IRQ: its GSI, trigger and
 * polarity are those of its interrupt source override where it has one; an extended interrupt gives the GSI itself.
 */
static bool acpi_resource(void *context, const aml_resource *resource)
{
    dos64_acpi_device *d = context;

    if(resource->type == AML_RESOURCE_MEMORY && d->memory_count < 4)
    {
        d->memory[d->memory_count]          = resource->minimum;
        d->memory_length[d->memory_count++] = resource->length;
    }
    else if(resource->type == AML_RESOURCE_ADDRESS && resource->flags == 0 && d->memory_count < 4)
    {
        d->memory[d->memory_count]          = resource->minimum + resource->translation;
        d->memory_length[d->memory_count++] = resource->length;
    }
    else if(resource->type == AML_RESOURCE_IRQ || resource->type == AML_RESOURCE_INTERRUPT)
        for(uint8_t i = 0; i < resource->count && d->interrupt_count < 4; i++)
        {
            uint32_t number = resource->numbers[i];
            uint8_t  flags  = resource->flags & (AML_IRQ_EDGE | AML_IRQ_ACTIVE_LOW);

            for(uint32_t o = 0; resource->type == AML_RESOURCE_IRQ && o < acpi_info.override_count; o++)
            {
                const acpi_override *override = &acpi_info.overrides[o];

                if(override->irq != number) continue;

                // MPS INTI flags: polarity in bits 0-1 and trigger mode in bits 2-3, 1 high or edge, 3 low or level, 0
                // as the bus conforms to, which leaves the descriptor's.
                if((override->flags & 3) == 1) flags &= (uint8_t)~AML_IRQ_ACTIVE_LOW;
                if((override->flags & 3) == 3) flags |= AML_IRQ_ACTIVE_LOW;
                if((override->flags >> 2 & 3) == 1) flags |= AML_IRQ_EDGE;
                if((override->flags >> 2 & 3) == 3) flags &= (uint8_t)~AML_IRQ_EDGE;

                number = override->gsi;
            }

            d->interrupt_flags[d->interrupt_count] = flags;
            d->interrupts[d->interrupt_count++]    = number;
        }

    return true;
}

DOS64_KERNEL_API bool dos64k_acpi_device(const char *id, uint32_t index, dos64_acpi_device *device)
{
    aml_namespace *ns = acpi_namespace();

    if(!ns || !id || !device) return false;

    for(aml_node *node = NULL; (node = acpi_find_device(id, node));)
    {
        if(!(aml_device_status(ns, node) & 1) || index-- > 0) continue;

        aml_object *crs = NULL;

        base_memset(device, 0, sizeof(*device));
        aml_path(node, device->path, sizeof(device->path));

        if(aml_evaluate(ns, node, "_CRS", NULL, 0, &crs) == AML_OK)
        {
            if(crs && crs->type == AML_BUFFER)
                aml_decode_resources(crs->buffer.data, crs->buffer.length, acpi_resource, device);

            aml_unref(ns, crs);
        }

        return true;
    }

    return false;
}

DOS64_KERNEL_API void *dos64k_dma_alloc(size_t bytes, uint64_t *physical)
{
    uint64_t pages = (bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    uint64_t base  = pages ? pmm_alloc_constrained(pages, PAGE_SIZE, DMA_LIMIT) : 0;

    if(!base) return NULL;

    void *block = phys_to_virt(base);

    base_memset(block, 0, pages * PAGE_SIZE);
    *physical = base;
    return block;
}

DOS64_KERNEL_API void dos64k_dma_free(void *block, size_t bytes)
{
    if(block) pmm_free(virt_to_phys(block), (bytes + PAGE_SIZE - 1) / PAGE_SIZE);
}

DOS64_KERNEL_API uint64_t dos64k_physical(const void *address)
{
    uint64_t physical;

    return vmm_translate((uint64_t)address, &physical) ? physical : 0;
}

DOS64_KERNEL_API bool dos64k_defer(dos64_callback function, void *context)
{ return work_defer((work_function)function, context); }

DOS64_KERNEL_API bool dos64k_fpu_begin(void) { return fpu_kernel_begin(); }

DOS64_KERNEL_API void dos64k_fpu_end(void) { fpu_kernel_end(); }

DOS64_KERNEL_API int dos64k_timer_add(uint32_t milliseconds, dos64_callback function, void *context)
{
    if(!function || milliseconds == 0) return -DOS64_E_INVALID_PARAMETER;

    if(!start_ticking()) return -DOS64_E_NOT_READY;

    // With interrupts off, so tick() never sees a slot half written. A removed timer whose run still waits in the
    // deferred work queue keeps its slot until that run, which then does nothing.
    uint64_t flags = cpu_save_flags_and_disable();

    for(int n = 0; n < TIMER_COUNT; n++)
        if(!timers[n].function && !timers[n].queued)
        {
            timers[n] = (timer){function, context, milliseconds, timer_ticks() + milliseconds, false};
            cpu_restore_flags(flags);
            return n;
        }

    cpu_restore_flags(flags);
    return -DOS64_E_NOT_READY;
}

DOS64_KERNEL_API void dos64k_timer_remove(int n)
{
    if(n < 0 || n >= TIMER_COUNT) return;

    uint64_t flags = cpu_save_flags_and_disable();

    timers[n].function = NULL;
    cpu_restore_flags(flags);
}