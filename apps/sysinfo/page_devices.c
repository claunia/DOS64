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
 * @file page_devices.c
 * @brief SYSINFO's pages of the buses: ACPI's tables and devices, PCI with its names, resources and capabilities, and
 * USB with its names and classes.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include "sysinfo.h"

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }

static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p + 4) << 32; }

static const char *or_dash(const char *s) { return s && s[0] ? s : "-"; }

// ----- ACPI

/** A whole table, from malloc, by its signature; NULL when there is none. */
static uint8_t *acpi_table(const char *signature, uint32_t *length)
{
    dos64_acpi_table_info info;

    for(unsigned i = 0; dos64_get_acpi_table(i, &info, NULL, 0) >= 0; i++)
    {
        if(memcmp(info.signature, signature, 4)) continue;

        uint8_t *t = malloc(info.length);

        if(t && dos64_get_acpi_table(i, &info, t, info.length) == (int64_t)info.length)
        {
            *length = info.length;
            return t;
        }

        free(t);
        return NULL;
    }

    return NULL;
}

static void fadt(doc *d)
{
    static const char *const profiles[] = {
        "Unspecified",        "Desktop", "Mobile", "Workstation", "Enterprise server", "SOHO server", "Appliance PC",
        "Performance server", "Tablet"};
    uint32_t length;
    uint8_t *t = acpi_table("FACP", &length);

    if(!t) return;

    doc_heading(d, "Fixed ACPI Description Table (FACP)");

    if(length > 45) doc_pair(d, "Preferred profile", "%s", t[45] < 9 ? profiles[t[45]] : "Reserved");

    if(length > 47) doc_pair(d, "SCI interrupt", "%u", get16(t + 46));

    if(length > 110)
    {
        uint16_t boot = get16(t + 109);

        doc_pair(d, "Legacy devices", "%s", boot & 1 ? "Yes" : "No");
        doc_pair(d, "8042 controller", "%s", boot & 2 ? "Yes" : "No");
        doc_pair(d, "VGA", "%s", boot & 4 ? "Not present" : "Present or unknown");
        doc_pair(d, "MSI", "%s", boot & 8 ? "Not supported" : "Supported");
        doc_pair(d, "CMOS clock", "%s", boot & 32 ? "Not present" : "Present");
    }

    if(length > 115)
    {
        uint32_t flags = get32(t + 112);

        doc_pair(d, "Hardware-reduced ACPI", "%s", flags >> 20 & 1 ? "Yes" : "No");
        doc_pair(d, "Low-power S0 idle", "%s", flags >> 21 & 1 ? "Yes" : "No");
        doc_pair(d, "Reset register", "%s", flags >> 10 & 1 ? "Supported" : "Not supported");
    }

    if(length > 131) doc_pair(d, "Version", "%u.%u", t[8], t[131] & 0xF);

    free(t);
}

static void madt(doc *d)
{
    uint32_t length;
    uint8_t *t = acpi_table("APIC", &length);

    if(!t) return;

    unsigned processors = 0, enabled = 0;

    doc_heading(d, "Multiple APIC Description Table (APIC)");
    doc_pair(d, "Local APIC address", "%08X", get32(t + 36));
    doc_pair(d, "PC-AT 8259 pair", "%s", get32(t + 40) & 1 ? "Yes" : "No");
    doc_table(d, "Entry\tDetails");

    for(uint32_t at = 44; at + 2 <= length && t[at + 1] >= 2 && at + t[at + 1] <= length; at += t[at + 1])
    {
        const uint8_t *e = t + at;

        switch(e[0])
        {
            case 0:
                processors++;
                enabled += e[4] & 1;
                doc_row(d, "Local APIC\tProcessor %u, APIC ID %u, %s", e[2], e[3], e[4] & 1 ? "enabled" : "disabled");
                break;
            case 1:
                doc_row(d, "I/O APIC\tID %u at %08X, interrupts from %u", e[2], get32(e + 4), get32(e + 8));
                break;
            case 2:
                doc_row(d, "Override\tIRQ %u to interrupt %u, flags %04X", e[3], get32(e + 4), get16(e + 8));
                break;
            case 3:
                doc_row(d, "NMI source\tInterrupt %u", get32(e + 4));
                break;
            case 4:
                if(e[2] == 0xFF)
                    doc_row(d, "Local APIC NMI\tEvery processor, LINT%u", e[5]);
                else
                    doc_row(d, "Local APIC NMI\tProcessor %u, LINT%u", e[2], e[5]);
                break;
            case 5:
                doc_row(d, "APIC address\t%016llX", (unsigned long long)get64(e + 4));
                break;
            case 9:
                processors++;
                enabled += get32(e + 8) & 1;
                doc_row(d, "Local x2APIC\tx2APIC ID %u, %s", get32(e + 4), get32(e + 8) & 1 ? "enabled" : "disabled");
                break;
            default:
                doc_row(d, "Type %u\t%u bytes", e[0], e[1]);
                break;
        }
    }

    doc_pair(d, "Processors", "%u, %u enabled", processors, enabled);
    free(t);
}

static void hpet_mcfg(doc *d)
{
    uint32_t length;
    uint8_t *t = acpi_table("HPET", &length);

    if(t && length >= 56)
    {
        doc_heading(d, "High Precision Event Timer (HPET)");
        doc_pair(d, "Address", "%016llX", (unsigned long long)get64(t + 44));
        doc_pair(d, "Vendor", "%04X", get16(t + 38));
        doc_pair(d, "Comparators", "%u", ((t[37] >> 0) & 0x1F) + 1);
        doc_pair(d, "Counter", "%s", t[37] & 0x20 ? "64-bit" : "32-bit");
        doc_pair(d, "Minimum tick", "%u", get16(t + 53));
    }

    free(t);

    if((t = acpi_table("MCFG", &length)))
    {
        doc_heading(d, "PCI Express configuration (MCFG)");
        doc_table(d, "Address\tSegment\tBuses");

        for(uint32_t at = 44; at + 16 <= length; at += 16)
            doc_row(d, "%016llX\t%u\t%u to %u", (unsigned long long)get64(t + at), get16(t + at + 8), t[at + 10],
                    t[at + 11]);

        free(t);
    }
}

/** What a _HID means, for the ones every PC has. */
static const char *hid_name(const char *hid)
{
    static const char *const names[][2] = {
        { "PNP0000",     "Interrupt controller (8259)"},
        { "PNP0100",                    "System timer"},
        { "PNP0103",                            "HPET"},
        { "PNP0200",                  "DMA controller"},
        { "PNP0303",                   "PS/2 keyboard"},
        { "PNP030B",                   "PS/2 keyboard"},
        { "PNP0400",                   "Parallel port"},
        { "PNP0401",               "ECP parallel port"},
        { "PNP0501",                     "Serial port"},
        { "PNP0700",               "Floppy controller"},
        { "PNP0800",                      "PC speaker"},
        { "PNP0A03",                         "PCI bus"},
        { "PNP0A05",               "Generic container"},
        { "PNP0A06",               "Generic container"},
        { "PNP0A08",                 "PCI Express bus"},
        { "PNP0B00",                 "Real-time clock"},
        { "PNP0C01",                    "System board"},
        { "PNP0C02",           "Motherboard resources"},
        { "PNP0C04",                "Math coprocessor"},
        { "PNP0C09",             "Embedded controller"},
        { "PNP0C0A",                         "Battery"},
        { "PNP0C0B",                             "Fan"},
        { "PNP0C0C",                    "Power button"},
        { "PNP0C0D",                             "Lid"},
        { "PNP0C0E",                    "Sleep button"},
        { "PNP0C0F",              "PCI interrupt link"},
        { "PNP0C14",                             "WMI"},
        { "PNP0C80",                   "Memory device"},
        { "PNP0F03",                      "PS/2 mouse"},
        { "PNP0F13",                      "PS/2 mouse"},
        {"ACPI0003",                      "AC adapter"},
        {"ACPI0004",                   "Module device"},
        {"ACPI0006",                       "GPE block"},
        {"ACPI0007",                       "Processor"},
        {"ACPI0010",             "Processor container"},
        {"ACPI000E",                      "Wake timer"},
        {"ACPI0013",            "Generic event device"},
        {"QEMU0002",     "QEMU firmware configuration"},
        {"QEMUVGID",           "QEMU VM generation ID"},
        { "PNP0D80", "Windows-compatible system power"},
    };

    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if(!strcmp(hid, names[i][0])) return names[i][1];

    return "";
}

void page_acpi(doc *d)
{
    dos64_acpi_table_info info;
    uint8_t               head[36];

    doc_heading(d, "Tables");
    doc_table(d, "Table\tOEM\tTable ID\t>Revision\tCreator\t>Size\tAddress");

    unsigned count = 0;

    for(unsigned i = 0; dos64_get_acpi_table(i, &info, head, sizeof(head)) >= 0; i++, count++)
    {
        // The FACS has no header of the others' kind.
        if(info.length < 36 || !memcmp(info.signature, "FACS", 4))
            doc_row(d, "%.4s\t-\t-\t-\t-\t%u\t%012llX", info.signature, info.length, (unsigned long long)info.address);
        else
            doc_row(d, "%.4s\t%.6s\t%.8s\t%u\t%.4s %X\t%u\t%012llX", info.signature, (char *)head + 10,
                    (char *)head + 16, head[8], (char *)head + 28, get32(head + 32), info.length,
                    (unsigned long long)info.address);
    }

    if(!count)
    {
        doc_text(d, "The firmware gives no ACPI tables.");
        return;
    }

    fadt(d);
    madt(d);
    hpet_mcfg(d);

    dos64_acpi_device_info dev;

    doc_heading(d, "Devices in the namespace");
    doc_table(d, "Path\tID\tDevice\tStatus");

    for(unsigned i = 0; dos64_get_acpi_device(i, &dev) >= 0; i++)
    {
        const char *name = hid_name(dev.hid);

        for(uint32_t c = 0; !name[0] && c < dev.cid_count; c++) name = hid_name(dev.cids[c]);

        doc_row(d, "%s\t%s\t%s\t%s", dev.path, dev.hid, or_dash(name),
                !(dev.status & 1) ? "Absent"
                : dev.status & 8  ? "Working"
                                  : "Present");
    }
}

// ----- PCI

static void pci_names(const dos64_pci_function *f, const char **vendor, const char **device)
{
    *vendor = sysinfo_names ? ids_pci_vendor(sysinfo_names, f->vendor_id) : NULL;
    *device = sysinfo_names ? ids_pci_device(sysinfo_names, f->vendor_id, f->device_id) : NULL;
}

static const char *capability_name(uint8_t id)
{
    static const char *const names[] = {NULL,
                                        "Power management",
                                        "AGP",
                                        "Vital product data",
                                        "Slot identification",
                                        "MSI",
                                        "CompactPCI hot swap",
                                        "PCI-X",
                                        "HyperTransport",
                                        "Vendor-specific",
                                        "Debug port",
                                        "CompactPCI resource control",
                                        "Hot-plug",
                                        "Bridge subsystem vendor ID",
                                        "AGP 8x",
                                        "Secure device",
                                        "PCI Express",
                                        "MSI-X",
                                        "SATA",
                                        "Advanced features",
                                        "Enhanced allocation",
                                        "Flattening portal bridge"};

    return id < sizeof(names) / sizeof(names[0]) && names[id] ? names[id] : "Unknown";
}

static const char *extended_name(uint16_t id)
{
    static const char *const names[] = {NULL,
                                        "Advanced error reporting",
                                        "Virtual channel",
                                        "Device serial number",
                                        "Power budgeting",
                                        "Root complex link declaration",
                                        "Root complex internal link control",
                                        "Root complex event collector",
                                        "Multi-function VC arbitration",
                                        "Virtual channel (MFVC)",
                                        "Root complex register block",
                                        "Vendor-specific",
                                        "Configuration access correlation",
                                        "Access control services",
                                        "Alternative routing ID",
                                        "Address translation services",
                                        "SR-IOV",
                                        "MR-IOV",
                                        "Multicast",
                                        "Page request",
                                        "AMD reserved",
                                        "Resizable BAR",
                                        "Dynamic power allocation",
                                        "TPH requester",
                                        "Latency tolerance reporting",
                                        "Secondary PCI Express",
                                        "Protocol multiplexing",
                                        "Process address space ID",
                                        "LN requester",
                                        "Downstream port containment",
                                        "L1 PM substates",
                                        "Precision time measurement",
                                        "M-PCIe",
                                        "FRS queueing",
                                        "Readiness time reporting",
                                        "Designated vendor-specific",
                                        "VF resizable BAR",
                                        "Data link feature",
                                        "Physical layer 16 GT/s",
                                        "Lane margining at the receiver",
                                        "Hierarchy ID",
                                        "Native PCIe enclosure management",
                                        "Physical layer 32 GT/s",
                                        "Alternate protocol",
                                        "System firmware intermediary"};

    return id < sizeof(names) / sizeof(names[0]) && names[id] ? names[id] : "Unknown";
}

static const char *link_speed(unsigned speed)
{
    static const char *const speeds[] = {"?", "2.5 GT/s", "5 GT/s", "8 GT/s", "16 GT/s", "32 GT/s", "64 GT/s"};

    return speed < sizeof(speeds) / sizeof(speeds[0]) ? speeds[speed] : "?";
}

static void pci_details(doc *d, const dos64_pci_function *f, const dos64_pci_config *c)
{
    const char *vendor, *device, *klass, *sub, *iface;
    char        heading[160], size[32];

    pci_names(f, &vendor, &device);
    snprintf(heading, sizeof(heading), "%02X:%02X.%u %s", f->bus, f->device, f->function,
             device   ? device
             : vendor ? vendor
                      : "Unknown device");
    doc_heading(d, heading);
    doc_pair(d, "Vendor", "%s (%04X)", vendor ? vendor : "Unknown", f->vendor_id);
    doc_pair(d, "Device", "%s (%04X)", device ? device : "Unknown", f->device_id);

    if(f->subsystem_vendor_id && f->subsystem_vendor_id != 0xFFFF)
    {
        const char *sv = sysinfo_names ? ids_pci_vendor(sysinfo_names, f->subsystem_vendor_id) : NULL;
        const char *sd = sysinfo_names ? ids_pci_subsystem(sysinfo_names, f->vendor_id, f->device_id,
                                                           f->subsystem_vendor_id, f->subsystem_id)
                                       : NULL;

        doc_pair(d, "Subsystem", "%s%s%s (%04X:%04X)", sv ? sv : "", sv && sd ? " " : "", sd ? sd : "",
                 f->subsystem_vendor_id, f->subsystem_id);
    }

    klass = sub = iface = NULL;

    if(sysinfo_names) ids_pci_class(sysinfo_names, f->class_code, f->subclass, f->prog_if, &klass, &sub, &iface);

    doc_pair(d, "Class", "%s%s%s (%02X%02X%02X)", or_dash(sub ? sub : klass), iface ? ", " : "", iface ? iface : "",
             f->class_code, f->subclass, f->prog_if);
    doc_pair(d, "Revision", "%02X", f->revision);
    doc_pair(d, "Driver", "%s", f->claimed ? "A driver has it" : "None loaded, or DOS64's own");

    if(!c) return;

    if(c->config[0x3D]) doc_pair(d, "Interrupt", "INT%c, line %u", 'A' + c->config[0x3D] - 1, c->config[0x3C]);

    for(int b = 0; b < 6; b++)
    {
        const dos64_pci_bar *bar = &c->bars[b];
        char                 name[8];

        if(!bar->size) continue;

        snprintf(name, sizeof(name), "BAR %d", b);
        doc_pair(d, name, "%s at %llX, %s%s", bar->io ? "I/O ports" : "Memory", (unsigned long long)bar->address,
                 sysinfo_size(bar->size, size, sizeof(size)), bar->prefetchable ? ", prefetchable" : "");
    }

    // The capabilities, walked from their list; PCI Express says its link.
    if(!(get16(c->config + 6) & 0x10)) return;

    char     list[512] = "";
    unsigned at        = c->config[0x34] & 0xFC;

    for(unsigned n = 0; at >= 0x40 && at < 256 && n < 48; n++, at = c->config[at + 1] & 0xFC)
    {
        uint8_t id = c->config[at];

        snprintf(list + strlen(list), sizeof(list) - strlen(list), "%s%s", list[0] ? ", " : "", capability_name(id));

        if(id == 0x10)
        {
            uint32_t cap    = get32(c->config + at + 0x0C);
            uint16_t status = get16(c->config + at + 0x12);

            doc_pair(d, "PCI Express link", "%s x%u, at most %s x%u", link_speed(status & 0xF), (status >> 4) & 0x3F,
                     link_speed(cap & 0xF), (cap >> 4) & 0x3F);
        }
    }

    if(list[0]) doc_pair(d, "Capabilities", "%s", list);

    // The extended ones, from 0x100.
    list[0] = '\0';

    for(unsigned ext = 0x100, n = 0; c->config_size > 256 && ext >= 0x100 && ext < 4096 && n < 48; n++)
    {
        uint32_t header = get32(c->config + ext);

        if(!header || header == 0xFFFFFFFF) break;

        snprintf(list + strlen(list), sizeof(list) - strlen(list), "%s%s", list[0] ? ", " : "",
                 extended_name(header & 0xFFFF));

        if((header & 0xFFFF) == 3 && ext + 12 <= 4096)
            doc_pair(d, "Serial number", "%08X%08X", get32(c->config + ext + 8), get32(c->config + ext + 4));

        ext = header >> 20;
    }

    if(list[0]) doc_pair(d, "Extended capabilities", "%s", list);
}

void page_pci(doc *d)
{
    dos64_pci_function f;
    dos64_pci_config  *c = malloc(sizeof(dos64_pci_config));
    unsigned           count;

    doc_heading(d, "PCI functions");
    doc_table(d, "Address\tIDs\tDevice");

    for(count = 0; dos64_get_pci_function(count, &f) >= 0; count++)
    {
        const char *vendor, *device;

        pci_names(&f, &vendor, &device);
        doc_row(d, "%02X:%02X.%u\t%04X:%04X\t%s%s%s", f.bus, f.device, f.function, f.vendor_id, f.device_id,
                vendor ? vendor : "", vendor && device ? " " : "",
                device   ? device
                : vendor ? ""
                         : "Unknown");
    }

    if(!count) doc_text(d, "There are no PCI functions.");

    for(unsigned i = 0; i < count; i++)
        if(dos64_get_pci_function(i, &f) >= 0) pci_details(d, &f, c && dos64_get_pci_config(i, c) >= 0 ? c : NULL);

    free(c);
}

// ----- USB

static const char *usb_speed(uint8_t speed)
{
    static const char *const speeds[] = {
        "?", "Low (1.5 Mb/s)", "Full (12 Mb/s)", "High (480 Mb/s)", "Super (5 Gb/s)", "Super+ (10 Gb/s)"};

    return speed < sizeof(speeds) / sizeof(speeds[0]) ? speeds[speed] : "?";
}

static int by_location(const void *a, const void *b)
{ return strcmp(((const dos64_usb_device_info *)a)->location, ((const dos64_usb_device_info *)b)->location); }

void page_usb(doc *d)
{
    dos64_usb_device_info devices[128];
    unsigned              count = 0;

    while(count < 128 && dos64_get_usb_device(count, &devices[count]) >= 0) count++;

    qsort(devices, count, sizeof(devices[0]), by_location);

    doc_heading(d, "USB devices");

    if(!count)
    {
        doc_text(d, "There are no USB devices, or no USB controller DOS64 drives.");
        return;
    }

    doc_table(d, "Port\tIDs\tDevice");

    for(unsigned i = 0; i < count; i++)
    {
        const dos64_usb_device_info *u      = &devices[i];
        const char                  *vendor = sysinfo_names ? ids_usb_vendor(sysinfo_names, u->vendor_id) : NULL;
        const char *product = sysinfo_names ? ids_usb_product(sysinfo_names, u->vendor_id, u->product_id) : NULL;

        doc_row(d, "%s\t%04X:%04X\t%s%s%s", u->location, u->vendor_id, u->product_id, vendor ? vendor : "",
                vendor && product ? " " : "",
                product  ? product
                : vendor ? ""
                         : "Unknown");
    }

    for(unsigned i = 0; i < count; i++)
    {
        const dos64_usb_device_info *u      = &devices[i];
        const char                  *vendor = sysinfo_names ? ids_usb_vendor(sysinfo_names, u->vendor_id) : NULL;
        const char *product = sysinfo_names ? ids_usb_product(sysinfo_names, u->vendor_id, u->product_id) : NULL;
        const char *klass = NULL, *sub = NULL, *protocol = NULL;
        char        heading[128];

        snprintf(heading, sizeof(heading), "%s %s", u->location, product ? product : vendor ? vendor : "USB device");
        doc_heading(d, heading);
        doc_pair(d, "Vendor", "%s (%04X)", vendor ? vendor : "Unknown", u->vendor_id);
        doc_pair(d, "Product", "%s (%04X)", product ? product : "Unknown", u->product_id);
        doc_pair(d, "Release", "%X.%02X", u->release >> 8, u->release & 0xFF);
        doc_pair(d, "Speed", "%s", usb_speed(u->speed));

        if(sysinfo_names)
            ids_usb_class(sysinfo_names, u->device_class, u->subclass, u->protocol, &klass, &sub, &protocol);

        if(u->device_class)
            doc_pair(d, "Class", "%s%s%s (%02X/%02X/%02X)", or_dash(klass), sub ? ", " : "", sub ? sub : "",
                     u->device_class, u->subclass, u->protocol);

        doc_pair(d, "Driver", "%s", u->claimed ? "A driver has it" : "None");

        for(unsigned n = 0; n < u->interface_count && n < DOS64_USB_INTERFACES; n++)
        {
            char name[24];

            klass = sub = protocol = NULL;

            if(sysinfo_names)
                ids_usb_class(sysinfo_names, u->interfaces[n].interface_class, u->interfaces[n].subclass,
                              u->interfaces[n].protocol, &klass, &sub, &protocol);

            snprintf(name, sizeof(name), "Interface %u", u->interfaces[n].number);
            doc_pair(d, name, "%s%s%s%s%s (%02X/%02X/%02X)", or_dash(klass), sub ? ", " : "", sub ? sub : "",
                     protocol ? ", " : "", protocol ? protocol : "", u->interfaces[n].interface_class,
                     u->interfaces[n].subclass, u->interfaces[n].protocol);
        }
    }
}