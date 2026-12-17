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
 * @file namespace.c
 * @brief The AML namespace: loading the DSDT and SSDTs into lib/acpi, the interpreter's access to the machine,
 * device initialization, the floppy controller and S5 power off.
 *
 * Methods run from copies of the tables on the kernel heap, as the firmware's ACPI memory is reclaimed. Operation
 * regions reach memory through a few device mappings that are reused, I/O ports directly, and PCI configuration
 * space through the PCI driver. Embedded controllers, SMBus and the other address spaces have no handler: the
 * methods that use them fail, and the devices they describe are taken as present.
 */

#include <base/string.h>

#include "acpi/acpi.h"
#include "arch/cpu.h"
#include "arch/irq.h"
#include "bus/pci.h"
#include "core/log.h"
#include "dev/hpet.h"
#include "dev/timer.h"
#include "mm/kheap.h"
#include "mm/vmm.h"

#define MAP_SLOTS 16

static aml_namespace *ns;
static acpi_floppy    floppy;
static bool           have_floppy;
static bool           have_s5;
static uint8_t        s5_types[2];  ///< SLP_TYPa and SLP_TYPb of \_S5.

static struct
{
    uint64_t page;
    uint8_t *mapped;
} slots[MAP_SLOTS];

static uint32_t next_slot;

/** A mapping of the page that holds @p address, from a small set of device mappings reused in turn. */
static volatile uint8_t *memory_at(uint64_t address)
{
    uint64_t page = address & ~0xFFFULL;

    for(uint32_t i = 0; i < MAP_SLOTS; i++)
        if(slots[i].mapped && slots[i].page == page) return slots[i].mapped + (address & 0xFFF);

    uint32_t i = next_slot++ % MAP_SLOTS;

    if(slots[i].mapped)
    {
        vmm_unmap((uint64_t)slots[i].mapped, 1);

        if(!vmm_map((uint64_t)slots[i].mapped, page, 1, VMM_WRITE | VMM_UNCACHED)) return NULL;
    }
    else if(!(slots[i].mapped = vmm_map_device(page, 4096, VMM_WRITE | VMM_UNCACHED)))
        return NULL;

    slots[i].page = page;

    return slots[i].mapped + (address & 0xFFF);
}

static bool memory_access(uint64_t address, uint8_t bytes, uint64_t *value, bool write)
{
    // An access that crosses a page is made a byte at a time.
    if((address & 0xFFF) + bytes > 4096)
    {
        for(uint8_t i = 0; i < bytes; i++)
        {
            uint64_t byte = write ? *value >> (8 * i) & 0xFF : 0;

            if(!memory_access(address + i, 1, &byte, write)) return false;

            if(!write) *value |= byte << (8 * i);
        }

        return true;
    }

    volatile uint8_t *p = memory_at(address);

    if(!p) return false;

    switch(bytes)
    {
        case 1:
            if(write)
                *p = (uint8_t)*value;
            else
                *value = *p;
            break;
        case 2:
            if(write)
                *(volatile uint16_t *)p = (uint16_t)*value;
            else
                *value = *(volatile uint16_t *)p;
            break;
        case 4:
            if(write)
                *(volatile uint32_t *)p = (uint32_t)*value;
            else
                *value = *(volatile uint32_t *)p;
            break;
        default:
            if(write)
                *(volatile uint64_t *)p = *value;
            else
                *value = *(volatile uint64_t *)p;
            break;
    }

    return true;
}

static bool port_access(uint64_t port, uint8_t bytes, uint64_t *value, bool write)
{
    if(port > 0xFFFF) return false;

    switch(bytes)
    {
        case 1:
            if(write)
                outb((uint16_t)port, (uint8_t)*value);
            else
                *value = inb((uint16_t)port);
            return true;
        case 2:
            if(write)
                outw((uint16_t)port, (uint16_t)*value);
            else
                *value = inw((uint16_t)port);
            return true;
        case 4:
            if(write)
                outl((uint16_t)port, (uint32_t)*value);
            else
                *value = inl((uint16_t)port);
            return true;
        default:
            return false;
    }
}

static bool pci_access(uint64_t address, uint8_t bytes, uint64_t *value, bool write)
{
    pci_device device = {.segment  = (uint16_t)(address >> 40),
                         .bus      = (uint8_t)(address >> 32),
                         .device   = (uint8_t)(address >> 24) & 0x1F,
                         .function = (uint8_t)(address >> 16) & 7};
    uint16_t   offset = (uint16_t)address & 0xFFF;
    uint32_t   shift  = (offset & 3) * 8;

    // Only segment 0 is reachable, and accesses stay within a register.
    if(device.segment || bytes > 4 || (offset & 3) + bytes > 4) return false;

    uint32_t dword = pci_read32(&device, offset & ~3);
    uint32_t mask  = bytes == 4 ? 0xFFFFFFFFU : ((1U << (8 * bytes)) - 1) << shift;

    if(!write)
    {
        *value = (dword & mask) >> shift;
        return true;
    }

    pci_write32(&device, offset & ~3, (dword & ~mask) | ((uint32_t)*value << shift & mask));

    return true;
}

static bool host_access(uint8_t space, uint64_t address, uint8_t width, uint64_t *value, bool write)
{
    uint8_t bytes = width / 8;

    switch(space)
    {
        case AML_SPACE_MEMORY:
            return memory_access(address, bytes, value, write);
        case AML_SPACE_IO:
            return port_access(address, bytes, value, write);
        case AML_SPACE_PCI:
            return pci_access(address, bytes, value, write);
        default:
            return false;
    }
}

// ----- Tracing: which registers a method touches, to see where firmware code waits.

static uint32_t trace_left;

static struct
{
    uint8_t  space, width;
    bool     write, ok;
    uint64_t address, value;
    uint32_t repeats;
} last_access;

static void trace_flush(void)
{
    if(last_access.repeats) klog("acpi", "  ...the same %u more times", last_access.repeats);

    last_access.repeats = 0;
}

void acpi_trace(uint32_t lines)
{
    trace_flush();
    trace_left        = lines;
    last_access.ok    = false;
    last_access.space = 0xFF;
}

/** Logs an access unless it repeats the last one, which is only counted: a polling loop shows as one line. */
static void trace(uint8_t space, uint64_t address, uint8_t width, uint64_t value, bool write, bool ok)
{
    if(!trace_left) return;

    if(space == last_access.space && address == last_access.address && width == last_access.width &&
       write == last_access.write && value == last_access.value && ok == last_access.ok)
    {
        last_access.repeats++;
        return;
    }

    trace_flush();
    last_access.space   = space;
    last_access.address = address;
    last_access.width   = width;
    last_access.write   = write;
    last_access.value   = value;
    last_access.ok      = ok;
    trace_left--;

    static const char *const spaces[] = {"memory", "I/O", "PCI", "EC", "SMBus", "CMOS", "PCI BAR", "IPMI"};

    klog("acpi", "  %s %s %llx, %u bits: %llx%s", write ? "write" : "read", space < 8 ? spaces[space] : "space?",
         (unsigned long long)address, width, (unsigned long long)value, ok ? "" : " (not supported)");
}

static bool host_read(void *context, uint8_t space, uint64_t address, uint8_t width, uint64_t *value)
{
    (void)context;
    *value = 0;

    bool ok = host_access(space, address, width, value, false);

    trace(space, address, width, *value, false, ok);
    return ok;
}

static bool host_write(void *context, uint8_t space, uint64_t address, uint8_t width, uint64_t value)
{
    (void)context;
    trace(space, address, width, value, true, true);

    bool ok = host_access(space, address, width, &value, true);

    // A write to the SMI command port raised an SMI: that it returned is worth a line of its own.
    if(space == AML_SPACE_IO && acpi_info.smi_command && address == acpi_info.smi_command)
    {
        if(trace_left)
            klog("acpi", "  the SMI returned");
        else
            klog("acpi", "AML wrote %llx to the SMI command port", (unsigned long long)value);
    }

    return ok;
}

/**
 * Sleep(): on the HPET, without waiting for interrupts. Firmware code raises SMIs, and on a real machine the tick's
 * interrupt could be gone after one; a Sleep that waited for it would never end. AML sleeps are short and rare.
 */
static void host_sleep(void *context, uint64_t milliseconds)
{
    (void)context;

    if(hpet_available())
        hpet_delay_us(milliseconds * 1000);
    else
        timer_sleep(milliseconds);
}

static void host_stall(void *context, uint64_t microseconds)
{
    (void)context;

    if(hpet_available())
        hpet_delay_us(microseconds);
    else
        for(uint64_t i = 0; i < microseconds; i++) io_wait();  // About a microsecond each.
}

static uint64_t host_timer(void *context)
{
    (void)context;

    return timer_ticks() * 10000;
}

static void host_log(void *context, const char *message)
{
    (void)context;
    klog("acpi", "%s", message);
}

/** Copies a definition block to the heap and loads it. */
static bool load(const acpi_header *table)
{
    void *copy;

    if(!table || !(copy = kmalloc(table->length))) return false;

    base_memcpy(copy, table, table->length);

    if(aml_load_table(ns, copy, table->length)) return true;

    kfree(copy);

    return false;
}

static const char *floppy_type(uint8_t type)
{
    static const char *const names[] = {"none", "360 KiB", "1.2 MiB", "720 KiB", "1.44 MiB", "2.88 MiB"};

    return type < sizeof(names) / sizeof(names[0]) ? names[type] : "unknown";
}

static void find_floppy(void)
{
    char path[64];

    if(!(have_floppy = aml_floppy_find(ns, 0, &floppy)))
    {
        klog("acpi", "no floppy disk controller (PNP0700)");
        return;
    }

    aml_path(floppy.node, path, sizeof(path));
    klog("acpi", "floppy disk controller %s at %xh, IRQ %d, DMA %d%s", path, floppy.base,
         floppy.irq == 0xFF ? -1 : floppy.irq, floppy.dma == 0xFF ? -1 : floppy.dma, floppy.has_fde ? "" : ", no _FDE");

    for(int i = 0; i < 4; i++)
    {
        const aml_floppy_drive *d = &floppy.drives[i];

        if(d->has_geometry)
            klog("acpi", "floppy drive %c: %s, type %u (%s), %u cylinders, %u heads, %u sectors", 'A' + i,
                 d->present ? "present" : "absent", d->type, floppy_type(d->type), d->max_cylinder + 1U,
                 d->max_head + 1U, d->max_sector);
        else if(d->present)
            klog("acpi", "floppy drive %c: present", 'A' + i);
    }
}

static void log_amd_smi_setup(const char *when);

static void find_s5(void)
{
    aml_object *s5;

    if(aml_evaluate(ns, NULL, "\\_S5", NULL, 0, &s5) != AML_OK) return;

    if(s5 && s5->type == AML_PACKAGE && s5->package.count >= 1)
    {
        uint64_t a = 0, b = 0;

        have_s5 = aml_to_integer(ns, s5->package.items[0], &a);

        if(s5->package.count >= 2) aml_to_integer(ns, s5->package.items[1], &b);

        s5_types[0] = (uint8_t)a;
        s5_types[1] = (uint8_t)b;
    }

    aml_unref(ns, s5);
}

void acpi_namespace_init(void)
{
    static const aml_host host  = {.allocate = kmalloc,
                                   .free     = kfree,
                                   .read     = host_read,
                                   .write    = host_write,
                                   .sleep    = host_sleep,
                                   .stall    = host_stall,
                                   .timer    = host_timer,
                                   .log      = host_log};
    uint32_t              ssdts = 0, nodes = 0;
    const acpi_header    *dsdt;

    if(!acpi_info.dsdt_address || !(dsdt = acpi_map_table(acpi_info.dsdt_address)))
    {
        klog("acpi", "no DSDT");
        return;
    }

    if(!(ns = aml_create(&host)) || !load(dsdt))
    {
        klog("acpi", "cannot load the DSDT");
        aml_destroy(ns);
        ns = NULL;
        return;
    }

    for(const acpi_header *ssdt; (ssdt = acpi_find_table("SSDT", ssdts)); ssdts++) load(ssdt);

    for(aml_node *n = aml_root(ns); n; n = aml_next_node(n)) nodes++;

    klog("acpi", "AML namespace: DSDT revision %u, %u SSDTs, %u objects", dsdt->revision, ssdts, nodes);

    // \_PIC tells the firmware which interrupt model the interrupt routing (_PRT) is for: 1 is the APIC.
    if(irq_uses_apic() && aml_find(ns, NULL, "\\_PIC"))
    {
        aml_object *mode = aml_integer(ns, 1), *result = NULL;

        aml_evaluate(ns, NULL, "\\_PIC", &mode, 1, &result);
        aml_unref(ns, mode);
        aml_unref(ns, result);
    }

    klog("acpi", "%u _INI methods run", aml_initialize(ns));

    log_amd_smi_setup("at boot");
    find_s5();
    find_floppy();
}

aml_namespace *acpi_namespace(void) { return ns; }

aml_node *acpi_find_device(const char *id, aml_node *after) { return ns ? aml_find_device(ns, id, after) : NULL; }

int acpi_evaluate(aml_node *scope, const char *path, aml_object **args, uint32_t count, aml_object **result)
{
    *result = NULL;

    return ns ? aml_evaluate(ns, scope, path, args, count, result) : AML_NOT_FOUND;
}

bool acpi_floppy_info(acpi_floppy *out)
{
    if(have_floppy) *out = floppy;

    return have_floppy;
}

/** Reads or writes @p bytes at @p offset into a fixed hardware register block, in I/O or memory space. */
static bool block_access(const acpi_address *r, uint32_t offset, uint8_t bytes, uint64_t *value, bool write)
{
    if(!r->address) return false;

    if(r->space == ACPI_SPACE_IO) return port_access(r->address + offset, bytes, value, write);

    if(r->space == ACPI_SPACE_MEMORY) return memory_access(r->address + offset, bytes, value, write);

    return false;
}

static bool pm1_access(const acpi_address *r, uint64_t *value, bool write)
{ return block_access(r, 0, 2, value, write); }

// AMD FCH SMI registers (in the ACPI MMIO area at FED80000): SMI status 2, whose bit 11 is the SMI command port's
// status, and SMI trigger 0, whose bit 28 is EOS, set by the firmware's handler at the end of each SMI. Until EOS
// is set again the FCH raises no other SMI.
#define FCH_SMI_STATUS2 0xFED80288ULL
#define FCH_SMI_TRIGGER 0xFED80298ULL
#define FCH_SMI_COMMAND (1ULL << 11)
#define FCH_SMI_EOS     (1ULL << 28)

/** Whether the processor is an AMD one, whose chipset is an FCH. */
static bool amd_fch(void)
{
    uint32_t a, b, c, d;

    cpuid(0, 0, &a, &b, &c, &d);

    return b == 0x68747541 && d == 0x69746E65 && c == 0x444D4163;  // "AuthenticAMD"
}

/** On an AMD chipset, logs the FCH registers that say how software SMIs and sleep-type writes are handled. */
static void log_amd_smi_setup(const char *when)
{
    if(!amd_fch()) return;

    uint64_t trigger = 0, sleep_smi = 0, command_port = 0, status[5] = {0};

    memory_access(FCH_SMI_TRIGGER, 4, &trigger, false);
    memory_access(0xFED802B0, 4, &sleep_smi, false);
    memory_access(0xFED8036A, 2, &command_port, false);

    for(int i = 0; i < 5; i++) memory_access(0xFED80280 + 4 * i, 4, &status[i], false);

    // On Zen processors (family 17h on), performance counter 0 counts the SMIs received (event 2Bh) from the first
    // call on: whether the processor takes the SMIs the FCH raises.
    static bool counting;
    uint32_t    a, b, c, d;

    cpuid(1, 0, &a, &b, &c, &d);

    bool zen = ((a >> 8) & 0xF) + ((a >> 20) & 0xFF) >= 0x17;

    if(zen && !counting)
    {
        wrmsr(0xC0010200, 0);
        wrmsr(0xC0010201, 0);
        wrmsr(0xC0010200, 0x2B | 1ULL << 16 | 1ULL << 17 | 1ULL << 22);
        counting = true;
    }

    unsigned long long smis = zen ? rdmsr(0xC0010201) & 0xFFFFFFFFFFFFULL : 0;

    klog("acpi",
         "AMD FCH %s: %llu SMIs received, SMI control %llx (EOS %u), B0 %llx, command port %llx, status %llx "
         "%llx %llx %llx %llx",
         when, smis, (unsigned long long)trigger, (trigger & FCH_SMI_EOS) ? 1U : 0U, (unsigned long long)sleep_smi,
         (unsigned long long)command_port, (unsigned long long)status[0], (unsigned long long)status[1],
         (unsigned long long)status[2], (unsigned long long)status[3], (unsigned long long)status[4]);
}

void acpi_log_smi_state(const char *when) { log_amd_smi_setup(when); }

/**
 * On an AMD chipset, finishes an SMI that was raised through the SMI command port and never handled: its status bit
 * is still set and EOS is clear, so the FCH raises no further SMI. Clears the status and sets EOS.
 */
static void finish_stuck_smi(void)
{
    if(!amd_fch()) return;

    uint64_t trigger = 0, status = 0;

    memory_access(FCH_SMI_TRIGGER, 4, &trigger, false);
    memory_access(FCH_SMI_STATUS2, 4, &status, false);

    if(trigger & FCH_SMI_EOS) return;

    klog("acpi", "an earlier SMI never finished (status 88 %llx): clearing it and setting EOS",
         (unsigned long long)status);

    uint64_t clear = status & FCH_SMI_COMMAND;

    if(clear) memory_access(FCH_SMI_STATUS2, 4, &clear, true);

    trigger |= FCH_SMI_EOS;
    memory_access(FCH_SMI_TRIGGER, 4, &trigger, true);
    log_amd_smi_setup("after");
}

void acpi_enable_mode(void)
{
    uint64_t control = 0;

    if(!pm1_access(&acpi_info.pm1a_control, &control, false) || (control & 1)) return;
    if(!acpi_info.smi_command || !acpi_info.acpi_enable) return;

    // SCI_EN, bit 0 of PM1 control, says the firmware is in ACPI mode. The SMI runs while the write is made: how long
    // the write takes says whether the firmware handled it at all.
    klog("acpi", "switching the firmware into ACPI mode: PM1a control %llx, writing %x to port %x",
         (unsigned long long)control, acpi_info.acpi_enable, acpi_info.smi_command);
    log_amd_smi_setup("before");
    finish_stuck_smi();

    uint64_t start = rdtsc();

    outb((uint16_t)acpi_info.smi_command, acpi_info.acpi_enable);

    uint64_t cycles = rdtsc() - start;

    pm1_access(&acpi_info.pm1a_control, &control, false);
    klog("acpi", "the write took %llu processor cycles; PM1a control %llx", (unsigned long long)cycles,
         (unsigned long long)control);
    log_amd_smi_setup("after the write");

    // Linux waits up to three seconds.
    for(int i = 0; i < 3000 && !(control & 1); i++)
    {
        host_stall(NULL, 1000);
        pm1_access(&acpi_info.pm1a_control, &control, false);
    }

    if(!(control & 1))
        klog("acpi", "the firmware stays out of ACPI mode: PM1a control %llx", (unsigned long long)control);
}

/** Logs the PM1 and GPE status and enable registers, which say which events are pending and which can wake. */
static void log_events(const char *when)
{
    uint64_t status = 0, enable = 0, gpe_status = 0, gpe_enable = 0;
    uint32_t half = acpi_info.gpe_lengths[0] / 2;

    block_access(&acpi_info.pm1a_event, 0, 2, &status, false);
    block_access(&acpi_info.pm1a_event, acpi_info.pm1_event_length / 2, 2, &enable, false);

    for(uint32_t i = 0; i < half && i < 8; i++)
    {
        uint64_t s = 0, e = 0;

        block_access(&acpi_info.gpe_blocks[0], i, 1, &s, false);
        block_access(&acpi_info.gpe_blocks[0], half + i, 1, &e, false);
        gpe_status |= s << (8 * i);
        gpe_enable |= e << (8 * i);
    }

    klog("power", "%s: PM1 status %llx enable %llx, GPE0 status %llx enable %llx", when, (unsigned long long)status,
         (unsigned long long)enable, (unsigned long long)gpe_status, (unsigned long long)gpe_enable);
}

/** Clears the PM1 fixed event status bits and every GPE status bit, and disables every GPE, as Linux does. */
static void quiet_events(void)
{
    // WAK_STS, RTC_STS, SLPBTN_STS, PWRBTN_STS, GBL_STS, BM_STS and TMR_STS: written ones clear them.
    uint64_t            fixed     = 0x8731;
    const acpi_address *events[2] = {&acpi_info.pm1a_event, &acpi_info.pm1b_event};

    for(int i = 0; i < 2; i++)
        if(acpi_info.pm1_event_length) block_access(events[i], 0, 2, &fixed, true);

    for(int b = 0; b < 2; b++)
    {
        uint32_t half = acpi_info.gpe_lengths[b] / 2;

        for(uint32_t i = 0; i < half; i++)
        {
            uint64_t off = 0, clear = 0xFF;

            block_access(&acpi_info.gpe_blocks[b], half + i, 1, &off, true);
            block_access(&acpi_info.gpe_blocks[b], i, 1, &clear, true);
        }
    }
}

void acpi_power_off(void)
{
    uint64_t control = 0;

    if(!have_s5 || !pm1_access(&acpi_info.pm1a_control, &control, false)) return;

    acpi_enable_mode();
    pm1_access(&acpi_info.pm1a_control, &control, false);
    klog("power", "entering S5 through ACPI: PM1a control %llx, SLP_TYP %u and %u", (unsigned long long)control,
         s5_types[0] & 7, s5_types[1] & 7);

    // Linux's sequence (acpi_hw_legacy_sleep): clear the wake and fixed event status, clear and disable the GPEs,
    // write SLP_TYP alone, flush the caches, then write it again with SLP_EN.
    log_events("before");
    quiet_events();
    log_events("cleared");

    const acpi_address *registers[2] = {&acpi_info.pm1a_control, &acpi_info.pm1b_control};

    for(int pass = 0; pass < 2; pass++)
    {
        if(pass) __asm__ volatile("wbinvd" : : : "memory");

        for(int i = 0; i < 2; i++)
        {
            uint64_t value = 0;

            if(!pm1_access(registers[i], &value, false)) continue;

            value = (value & ~(7ULL << 10 | 1ULL << 13)) | (uint64_t)(s5_types[i] & 7) << 10;

            if(pass) value |= 1ULL << 13;

            pm1_access(registers[i], &value, true);
        }
    }

    for(int i = 0; i < 1000000; i++) io_wait();

    pm1_access(&acpi_info.pm1a_control, &control, false);
    klog("power", "still on after S5: PM1a control %llx", (unsigned long long)control);
    log_events("after");
}