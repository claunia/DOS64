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
 * @file pci.c
 * @brief PCI configuration space, enumeration and device setup.
 */

#include "bus/pci.h"
#include <base/string.h>
#include "acpi/aml.h"

#include "acpi/acpi.h"
#include "arch/apic.h"
#include "arch/cpu.h"
#include "core/log.h"
#include "mm/vmm.h"

#define LEGACY_ADDRESS 0xCF8
#define LEGACY_DATA    0xCFC

#define CAPABILITY_MSI      0x05
#define CAPABILITY_EXPRESS  0x10
#define CAPABILITY_MSIX     0x11
#define STATUS_CAPABILITIES 0x0010
#define LEGACY_LIMIT        0x100  ///< The ports reach only the first 256 bytes of a function's configuration space.

static pci_device devices[PCI_MAX_DEVICES];
static uint32_t   device_count;

/// Each function's BARs, sized once when the buses are scanned, before any driver starts, as sizing one turns its
/// decoding off for a moment.
static pci_bar bars[PCI_MAX_DEVICES][6];
static uint8_t bars_valid[PCI_MAX_DEVICES];  ///< A bit for each BAR that holds a range.
static uint8_t scanned[256 / 8];             ///< The buses scanned.

/// The ECAM window of segment ecam_segment, if ACPI describes one: bus_start's configuration space is at ecam. Only
/// segment 0 is scanned, and the ports reach only it.
static volatile uint8_t *ecam;
static uint16_t          ecam_segment;
static uint8_t           ecam_bus_start;
static uint8_t           ecam_bus_end;

/** Address of a register in the ECAM window, or NULL when the segment, the bus or the offset is outside it. */
static volatile uint8_t *ecam_address(uint16_t segment, uint8_t bus, uint8_t device, uint8_t function, uint16_t offset)
{
    // Past its 4 KB, a function's configuration space would run into the next function's.
    if(!ecam || segment != ecam_segment || bus < ecam_bus_start || bus > ecam_bus_end || offset >= 0x1000) return NULL;

    return ecam + ((uint64_t)(bus - ecam_bus_start) << 20 | (uint64_t)device << 15 | (uint64_t)function << 12 | offset);
}

static uint32_t legacy_select(uint8_t bus, uint8_t device, uint8_t function, uint16_t offset)
{ return 0x80000000U | (uint32_t)bus << 16 | (uint32_t)device << 11 | (uint32_t)function << 8 | (offset & 0xFC); }

/** Reads a double word of segment 0's configuration space: all ones where neither ECAM nor the ports reach. */
static uint32_t raw_read32(uint8_t bus, uint8_t device, uint8_t function, uint16_t offset)
{
    volatile uint8_t *mapped = ecam_address(0, bus, device, function, offset);

    if(mapped) return *(volatile uint32_t *)mapped;

    // The ports would read offset 0x100 and up from the first 256 bytes instead.
    if(offset >= LEGACY_LIMIT) return 0xFFFFFFFF;

    uint64_t flags = cpu_save_flags_and_disable();

    outl(LEGACY_ADDRESS, legacy_select(bus, device, function, offset));

    uint32_t value = inl(LEGACY_DATA);

    cpu_restore_flags(flags);

    return value;
}

static void raw_write32(uint8_t bus, uint8_t device, uint8_t function, uint16_t offset, uint32_t value)
{
    volatile uint8_t *mapped = ecam_address(0, bus, device, function, offset);

    if(mapped)
    {
        *(volatile uint32_t *)mapped = value;
        return;
    }

    if(offset >= LEGACY_LIMIT) return;

    uint64_t flags = cpu_save_flags_and_disable();

    outl(LEGACY_ADDRESS, legacy_select(bus, device, function, offset));
    outl(LEGACY_DATA, value);
    cpu_restore_flags(flags);
}

uint32_t pci_read32(const pci_device *d, uint16_t offset)
{ return d->segment == 0 ? raw_read32(d->bus, d->device, d->function, offset & ~3) : 0xFFFFFFFF; }

uint16_t pci_read16(const pci_device *d, uint16_t offset)
{ return (uint16_t)(pci_read32(d, offset) >> ((offset & 2) * 8)); }

uint8_t pci_read8(const pci_device *d, uint16_t offset)
{ return (uint8_t)(pci_read32(d, offset) >> ((offset & 3) * 8)); }

void pci_write32(const pci_device *d, uint16_t offset, uint32_t value)
{
    if(d->segment == 0) raw_write32(d->bus, d->device, d->function, offset & ~3, value);
}

static uint8_t find_capability(const pci_device *d, uint8_t id);

/**
 * The bits of the double word at @p aligned that are cleared by writing ones to them: the status registers beside the
 * command register and beside a bridge's I/O base and limit, PCI Express's device, link and slot status, and its root
 * status's PME bit.
 */
static uint32_t write_one_to_clear(const pci_device *d, uint16_t aligned)
{
    if(aligned == PCI_COMMAND || (d->header_type == 1 && aligned == 0x1C)) return 0xFFFF0000U;

    if(aligned < 0x40 || aligned >= LEGACY_LIMIT) return 0;

    uint8_t express = find_capability(d, CAPABILITY_EXPRESS);

    if(!express) return 0;

    if(aligned == express + 0x08 || aligned == express + 0x10 || aligned == express + 0x18) return 0xFFFF0000U;

    return aligned == express + 0x20 ? 0x00010000U : 0;
}

/**
 * Writes @p bytes bytes of @p value at @p offset, inside one double word: the rest of it is written back as read,
 * but for the bits that a one would clear, which are written as zeros.
 */
static void write_part(const pci_device *d, uint16_t offset, unsigned bytes, uint32_t value)
{
    uint16_t aligned = offset & ~3;
    uint32_t shift   = (offset & 3) * 8;
    uint32_t mask    = (bytes == 1 ? 0xFFU : 0xFFFFU) << shift;
    uint32_t word    = pci_read32(d, aligned) & ~write_one_to_clear(d, aligned);

    pci_write32(d, aligned, (word & ~mask) | (value << shift & mask));
}

void pci_write16(const pci_device *d, uint16_t offset, uint16_t value) { write_part(d, offset & ~1, 2, value); }

void pci_write8(const pci_device *d, uint16_t offset, uint8_t value) { write_part(d, offset, 1, value); }

static void scan_bus(uint8_t bus, int depth);

static void add_function(uint8_t bus, uint8_t device, uint8_t function, int depth)
{
    uint32_t id = raw_read32(bus, device, function, PCI_VENDOR_ID);

    if((id & 0xFFFF) == 0xFFFF || device_count == PCI_MAX_DEVICES) return;

    uint32_t    class_revision = raw_read32(bus, device, function, PCI_CLASS_REVISION);
    pci_device *d              = &devices[device_count++];

    *d = (pci_device){.bus         = bus,
                      .device      = device,
                      .function    = function,
                      .vendor_id   = (uint16_t)id,
                      .device_id   = (uint16_t)(id >> 16),
                      .class_code  = (uint8_t)(class_revision >> 24),
                      .subclass    = (uint8_t)(class_revision >> 16),
                      .prog_if     = (uint8_t)(class_revision >> 8),
                      .revision    = (uint8_t)class_revision,
                      .header_type = (uint8_t)(raw_read32(bus, device, function, 0x0C) >> 16) & 0x7F};

    klog("pci", "%02x:%02x.%u %04x:%04x class %02x.%02x.%02x", bus, device, function, d->vendor_id, d->device_id,
         d->class_code, d->subclass, d->prog_if);

    // PCI-to-PCI bridges lead to more buses.
    if(d->class_code == 0x06 && d->subclass == 0x04 && depth < 16)
    {
        uint8_t secondary = (uint8_t)(raw_read32(bus, device, function, 0x18) >> 8);

        if(secondary > bus) scan_bus(secondary, depth + 1);
    }
}

static void scan_bus(uint8_t bus, int depth)
{
    // A bus is scanned once, however many ways lead to it: twice would give each of its devices two drivers.
    if(scanned[bus / 8] & 1u << (bus % 8)) return;

    scanned[bus / 8] |= (uint8_t)(1u << (bus % 8));

    for(uint8_t device = 0; device < 32; device++)
    {
        if((raw_read32(bus, device, 0, PCI_VENDOR_ID) & 0xFFFF) == 0xFFFF) continue;

        bool multifunction = (raw_read32(bus, device, 0, 0x0C) >> 16) & 0x80;

        for(uint8_t function = 0; function < (multifunction ? 8 : 1); function++)
            add_function(bus, device, function, depth);
    }
}

/** Maps ECAM at @p base, which is bus 0's place in it, for buses @p start to @p end of segment 0. */
static bool map_ecam(uint64_t base, uint8_t start, uint8_t end)
{
    uint64_t size = ((uint64_t)(end - start) + 1) << 20;

    ecam = vmm_map_device(base + ((uint64_t)start << 20), size, VMM_WRITE | VMM_UNCACHED);

    if(!ecam) return false;

    ecam_segment   = 0;
    ecam_bus_start = start;
    ecam_bus_end   = end;
    return true;
}

/** Scans the root buses: bus 0, and those of other host bridges among bus 0's device 0 functions. */
/** Sizes every function's BARs, the upper half of a 64-bit one left out. */
static void probe_bars(void)
{
    base_memset(bars_valid, 0, sizeof(bars_valid));

    for(uint32_t i = 0; i < device_count; i++)
        for(uint32_t b = 0; b < 6; b++)
        {
            uint32_t raw = pci_read32(&devices[i], (uint16_t)(PCI_BAR0 + b * 4));

            if(pci_read_bar(&devices[i], b, &bars[i][b]) && bars[i][b].size) bars_valid[i] |= (uint8_t)(1 << b);

            if(!(raw & 1) && ((raw >> 1) & 3) == 2) b++;
        }
}

static void scan_roots(void)
{
    // Several host bridges (functions of device 0 on bus 0 that are host bridges) mean several root buses. Other
    // functions there, such as AMD's IOMMU at 00:00.2, are devices of bus 0.
    scan_bus(0, 0);

    if((raw_read32(0, 0, 0, 0x0C) >> 16) & 0x80)
        for(uint8_t function = 1; function < 8; function++)
            if((raw_read32(0, 0, function, PCI_VENDOR_ID) & 0xFFFF) != 0xFFFF &&
               raw_read32(0, 0, function, PCI_CLASS_REVISION) >> 16 == 0x0600)
                scan_bus(function, 0);
}

void pci_init(void)
{
    for(uint32_t i = 0; i < acpi_info.ecam_count; i++)
    {
        const acpi_ecam *e = &acpi_info.ecam[i];

        if(e->segment != 0) continue;

        // MCFG's base address is the place bus 0 would have, whatever bus the range starts at.
        map_ecam(e->base, e->bus_start, e->bus_end);
        break;
    }

    klog("pci", "configuration space through %s", ecam ? "ECAM" : "ports 0xCF8/0xCFC");
    scan_roots();
    probe_bars();
    klog("pci", "%u devices", device_count);
}

/** Takes the bus number range of a host bridge's _CRS. */
static bool bus_range(void *context, const aml_resource *resource)
{
    uint64_t *range = context;

    if(resource->type != AML_RESOURCE_ADDRESS || resource->flags != 2) return true;

    range[0] = resource->minimum;
    range[1] = resource->maximum;
    return false;
}

/** The namespace node of host bridge of root bus @p bus: a PNP0A08 or PNP0A03 of segment 0 whose _BBN is it. */
static aml_node *root_bridge(aml_namespace *ns, uint8_t bus)
{
    static const char *const ids[] = {"PNP0A08", "PNP0A03"};

    for(int i = 0; i < 2; i++)
        for(aml_node *bridge = NULL; (bridge = acpi_find_device(ids[i], bridge));)
        {
            uint64_t first = 0, segment = 0;

            aml_evaluate_integer(ns, bridge, "_BBN", &first);
            aml_evaluate_integer(ns, bridge, "_SEG", &segment);

            if(segment == 0 && first == bus) return bridge;
        }

    return NULL;
}

/** The child of @p parent whose _ADR is device @p device, function @p function, or NULL. */
static aml_node *child_at(aml_namespace *ns, aml_node *parent, uint8_t device, uint8_t function)
{
    if(!parent) return NULL;

    for(aml_node *child = parent->children; child; child = child->next)
    {
        uint64_t address;

        if(aml_evaluate_integer(ns, child, "_ADR", &address) == AML_OK &&
           address == ((uint64_t)device << 16 | function))
            return child;
    }

    return NULL;
}

/** The bridge whose secondary bus is @p bus, or NULL. */
static const pci_device *bridge_to(uint8_t bus)
{
    for(uint32_t i = 0; i < device_count; i++)
    {
        const pci_device *d = &devices[i];

        if((d->header_type & 0x7F) == 1 && pci_read8(d, PCI_SECONDARY_BUS) == bus) return d;
    }

    return NULL;
}

/** The namespace node of the PCI function @p d, through its bridges, or NULL when ACPI does not describe it. */
static aml_node *node_of(aml_namespace *ns, const pci_device *d)
{
    const pci_device *bridge = bridge_to(d->bus);
    aml_node         *parent = bridge ? node_of(ns, bridge) : root_bridge(ns, d->bus);

    return child_at(ns, parent, d->device, d->function);
}

/** Takes a link device's first interrupt, with its trigger and polarity. */
static bool link_interrupt(void *context, const aml_resource *resource)
{
    uint32_t *out = context;

    if((resource->type != AML_RESOURCE_IRQ && resource->type != AML_RESOURCE_INTERRUPT) || resource->count == 0)
        return true;

    out[0] = resource->numbers[0];
    out[1] = resource->flags;
    out[2] = 1;
    return false;
}

/**
 * Looks @p device's @p pin (0 for INTA) up in @p scope's _PRT: true, with the GSI, when an entry routes it, either
 * straight to a GSI (level triggered, active low) or through a link device, whose _CRS says.
 */
static bool prt_route(aml_namespace *ns, aml_node *scope, uint8_t device, uint8_t pin, uint32_t *gsi, bool *level,
                      bool *active_low)
{
    aml_object *prt   = NULL;
    bool        found = false;

    if(!scope || aml_evaluate(ns, scope, "_PRT", NULL, 0, &prt) != AML_OK || !prt) return false;

    for(uint32_t i = 0; prt->type == AML_PACKAGE && i < prt->package.count && !found; i++)
    {
        aml_object *entry = prt->package.items[i];
        uint64_t    address, entry_pin, index;

        if(!entry || entry->type != AML_PACKAGE || entry->package.count < 4 ||
           !aml_to_integer(ns, entry->package.items[0], &address) ||
           !aml_to_integer(ns, entry->package.items[1], &entry_pin) ||
           !aml_to_integer(ns, entry->package.items[3], &index) || (address >> 16) != device || entry_pin != pin)
            continue;

        aml_object *source = entry->package.items[2];
        aml_node   *link   = NULL;

        if(source && source->type == AML_REFERENCE)
            link = source->reference.node;
        else if(source && source->type == AML_STRING)
        {
            // A name, looked up as ACPI does: from the bridge's scope, then each one above it.
            for(aml_node *at = scope; at && !link; at = at->parent) link = aml_find(ns, at, source->string.data);

            if(!link) link = aml_find(ns, NULL, source->string.data);

            if(!link) continue;
        }

        if(!link)
        {
            // No link device: the index is the GSI, level triggered and active low, as PCI's lines are.
            *gsi        = (uint32_t)index;
            *level      = true;
            *active_low = true;
            found       = true;
            continue;
        }

        aml_object *crs          = NULL;
        uint32_t    interrupt[3] = {0};

        if(aml_evaluate(ns, link, "_CRS", NULL, 0, &crs) == AML_OK && crs && crs->type == AML_BUFFER)
            aml_decode_resources(crs->buffer.data, crs->buffer.length, link_interrupt, interrupt);

        aml_unref(ns, crs);

        if(interrupt[2])
        {
            *gsi        = interrupt[0];
            *level      = !(interrupt[1] & AML_IRQ_EDGE);
            *active_low = interrupt[1] & AML_IRQ_ACTIVE_LOW;
            found       = true;
        }
    }

    aml_unref(ns, prt);
    return found;
}

bool pci_intx_route(const pci_device *device, uint32_t *gsi, bool *level, bool *active_low)
{
    aml_namespace *ns  = acpi_namespace();
    uint8_t        pin = pci_read8(device, PCI_INTERRUPT_PIN);

    if(!ns || pin < 1 || pin > 4) return false;

    pin--;

    // Up through the bridges: one that ACPI gives a _PRT routes its bus's lines; one without it swizzles them, the
    // device number turning the pin, onto its own line on the bus above.
    for(const pci_device *d = device;;)
    {
        const pci_device *bridge = bridge_to(d->bus);
        aml_node         *scope  = bridge ? node_of(ns, bridge) : root_bridge(ns, d->bus);

        if(prt_route(ns, scope, d->device, pin, gsi, level, active_low)) return true;

        if(!bridge) return false;

        pin = (uint8_t)((pin + d->device) % 4);
        d   = bridge;
    }
}

void pci_acpi_init(void)
{
    aml_namespace *ns = acpi_namespace();

    // Machines without MCFG, such as QEMU's microvm, give a PCIe host bridge's ECAM as its _CBA alone; with MCFG the
    // buses were found already.
    if(ecam || !ns) return;

    for(aml_node *bridge = NULL; (bridge = acpi_find_device("PNP0A08", bridge));)
    {
        uint64_t base = 0, segment = 0, first = 0;

        if(aml_evaluate_integer(ns, bridge, "_CBA", &base) != AML_OK || !base) continue;

        if(aml_evaluate_integer(ns, bridge, "_SEG", &segment) == AML_OK && segment != 0) continue;

        aml_evaluate_integer(ns, bridge, "_BBN", &first);

        uint64_t    range[2] = {first, 255};
        aml_object *crs      = NULL;

        if(aml_evaluate(ns, bridge, "_CRS", NULL, 0, &crs) == AML_OK)
        {
            if(crs && crs->type == AML_BUFFER)
                aml_decode_resources(crs->buffer.data, crs->buffer.length, bus_range, range);

            aml_unref(ns, crs);
        }

        if(range[0] > range[1] || range[1] > 255 || !map_ecam(base, (uint8_t)range[0], (uint8_t)range[1])) continue;

        char path[64];

        aml_path(bridge, path, sizeof(path));
        klog("pci", "no MCFG: ECAM at %llx for buses %u to %u, from %s's _CBA", (unsigned long long)base,
             (unsigned)range[0], (unsigned)range[1], path);

        // The ports found nothing worth keeping where configuration space is only through ECAM: the buses are scanned
        // again, before any driver has started.
        device_count = 0;
        base_memset(scanned, 0, sizeof(scanned));
        scan_roots();
        probe_bars();
        klog("pci", "%u devices", device_count);
        return;
    }
}

uint32_t pci_device_count(void) { return device_count; }

const pci_device *pci_get(uint32_t index) { return index < device_count ? &devices[index] : NULL; }

bool pci_cached_bar(uint32_t index, uint32_t bar, pci_bar *out)
{
    if(index >= device_count || bar > 5 || !(bars_valid[index] >> bar & 1)) return false;

    *out = bars[index][bar];
    return true;
}

bool pci_has_extended(const pci_device *d)
{ return ecam_address(d->segment, d->bus, d->device, d->function, LEGACY_LIMIT) != NULL; }

const pci_device *pci_find_class(uint8_t class_code, uint8_t subclass, uint8_t prog_if, uint32_t index)
{
    for(uint32_t i = 0; i < device_count; i++)
    {
        const pci_device *d = &devices[i];

        if(d->class_code == class_code && d->subclass == subclass && (prog_if == 0xFF || d->prog_if == prog_if) &&
           index-- == 0)
            return d;
    }

    return NULL;
}

bool pci_read_bar(const pci_device *d, uint32_t index, pci_bar *bar)
{
    if(index > 5 || (d->header_type == 1 && index > 1)) return false;

    uint16_t offset   = (uint16_t)(PCI_BAR0 + index * 4);
    uint32_t original = pci_read32(d, offset);
    uint16_t command  = pci_read16(d, PCI_COMMAND);

    // Decoding stays off while the BAR is probed, so the all-ones address never claims anything.
    pci_write16(d, PCI_COMMAND, command & ~(PCI_COMMAND_IO | PCI_COMMAND_MEMORY));

    bar->io = original & 1;

    if(bar->io)
    {
        pci_write32(d, offset, 0xFFFFFFFF);
        uint32_t mask = pci_read32(d, offset) & ~3U;
        pci_write32(d, offset, original);

        bar->address      = original & ~3U;
        bar->size         = mask ? (~mask & 0xFFFF) + 1 : 0;
        bar->prefetchable = false;
    }
    else
    {
        bool     wide  = ((original >> 1) & 3) == 2;
        uint32_t upper = wide ? pci_read32(d, offset + 4) : 0;

        pci_write32(d, offset, 0xFFFFFFFF);
        uint64_t mask = pci_read32(d, offset) & ~0xFULL;
        pci_write32(d, offset, original);

        if(wide)
        {
            pci_write32(d, offset + 4, 0xFFFFFFFF);
            mask |= (uint64_t)pci_read32(d, offset + 4) << 32;
            pci_write32(d, offset + 4, upper);
        }
        else
            mask |= 0xFFFFFFFF00000000ULL;

        // A 32-bit BAR whose address bits all read back as zero is not implemented: its upper half, set to ones
        // above, must not make it look 4 GB long.
        bar->address      = (original & ~0xFULL) | (uint64_t)upper << 32;
        bar->size         = (wide ? mask : mask & 0xFFFFFFFFULL) ? ~mask + 1 : 0;
        bar->prefetchable = original & 8;
    }

    pci_write16(d, PCI_COMMAND, command);

    return bar->size != 0;
}

void pci_enable(const pci_device *d)
{
    pci_write16(d, PCI_COMMAND,
                pci_read16(d, PCI_COMMAND) | PCI_COMMAND_IO | PCI_COMMAND_MEMORY | PCI_COMMAND_BUS_MASTER);
}

/** Finds a capability in the device's list. Returns its offset, or 0. */
static uint8_t find_capability(const pci_device *d, uint8_t id)
{
    if(!(pci_read16(d, PCI_STATUS) & STATUS_CAPABILITIES)) return 0;

    uint8_t offset = pci_read8(d, PCI_CAPABILITIES) & 0xFC;

    for(int guard = 0; offset && guard < 48; guard++)
    {
        if(pci_read8(d, offset) == id) return offset;

        offset = pci_read8(d, offset + 1) & 0xFC;
    }

    return 0;
}

bool pci_enable_msi(const pci_device *d, uint8_t vector)
{
    uint8_t cap = find_capability(d, CAPABILITY_MSI);

    if(!cap) return false;

    uint16_t control = pci_read16(d, cap + 2);
    bool     wide    = control & 0x80;
    uint32_t apic_id = lapic_id();

    // Fixed delivery to this CPU's local APIC, edge triggered.
    pci_write32(d, cap + 4, 0xFEE00000U | apic_id << 12);

    if(wide)
    {
        pci_write32(d, cap + 8, 0);
        pci_write16(d, cap + 12, vector);
    }
    else
        pci_write16(d, cap + 8, vector);

    // One message, enabled; and the legacy INTx line off.
    pci_write16(d, cap + 2, (uint16_t)((control & ~0x0070) | 0x0001));
    pci_write16(d, PCI_COMMAND, pci_read16(d, PCI_COMMAND) | PCI_COMMAND_NO_INTERRUPTS);

    return true;
}

bool pci_enable_msix(const pci_device *d, uint32_t entry, uint8_t vector)
{
    uint8_t cap = find_capability(d, CAPABILITY_MSIX);

    if(!cap) return false;

    uint16_t control = pci_read16(d, cap + 2);
    uint32_t table   = pci_read32(d, cap + 4);
    uint32_t entries = (control & 0x7FF) + 1U;
    pci_bar  bar;

    // The BAR as the scan sized it: sizing it again would turn the device's decoding off while it may be at work.
    if(entry >= entries || !pci_cached_bar((uint32_t)(d - devices), table & 7, &bar) || bar.io) return false;

    volatile uint32_t *slot = vmm_map_device(bar.address + (table & ~7U) + entry * 16ULL, 16, VMM_WRITE | VMM_UNCACHED);

    if(!slot) return false;

    uint32_t apic_id = lapic_id();

    // Enabled with every vector masked while the entry changes, then the entry unmasked: fixed delivery to this CPU's
    // local APIC, edge triggered.
    pci_write16(d, cap + 2, (uint16_t)(control | 0xC000));
    slot[0] = 0xFEE00000U | apic_id << 12;
    slot[1] = 0;
    slot[2] = vector;
    slot[3] = 0;
    pci_write16(d, cap + 2, (uint16_t)((control | 0x8000) & ~0x4000));
    pci_write16(d, PCI_COMMAND, pci_read16(d, PCI_COMMAND) | PCI_COMMAND_NO_INTERRUPTS);

    return true;
}

void pci_disable_msi(const pci_device *d)
{
    uint8_t msi  = find_capability(d, CAPABILITY_MSI);
    uint8_t msix = find_capability(d, CAPABILITY_MSIX);

    if(msi) pci_write16(d, msi + 2, (uint16_t)(pci_read16(d, msi + 2) & ~0x0001));

    if(msix) pci_write16(d, msix + 2, (uint16_t)(pci_read16(d, msix + 2) & ~0x8000));
}