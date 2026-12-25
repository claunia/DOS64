// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file pcidevs.c
 * @brief The PCI functions, as the kernel found them: each with its address, IDs and class, its resources (the
 * memory and I/O ranges of its BARs, and its interrupt line), and the names DOS64 knows for its maker, itself and its
 * class, from \DOS64\SYSINFO.IDS, the PCI and USB names SYSINFO shows.
 *
 * PCIDEVS lists them; PCIDEVS file takes the names from another copy of SYSINFO.IDS.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

/*
 * SYSINFO.IDS is little-endian: "DOS64IDS", its version, 1, and how many sections follow, then a table of the
 * sections, each its kind, its records, their offset in the file and the size of each, 4 numbers of 32 bits. A
 * section's records are sorted by their keys and end with the offset of their name among the strings, the section of
 * kind 9, whose count is its bytes. The program uses these kinds, whose keys are numbers of 16 bits or bytes:
 */
#define IDS_PCI_VENDORS 1  ///< The vendor, then 0.
#define IDS_PCI_DEVICES 2  ///< The vendor, then the device.
#define IDS_PCI_CLASSES 4  ///< The class, the subclass and the interface, bytes, then 1, 2 or 3 for which it names.
#define IDS_STRINGS     9
#define IDS_KINDS       11

static struct
{
    uint8_t *data;
    size_t   length;

    struct
    {
        const uint8_t *records;
        uint32_t       count, size;
    } sections[IDS_KINDS];
} names;

static uint32_t get16(const uint8_t *p) { return (uint32_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return get16(p) | get16(p + 2) << 16; }

/** Reads the names from @p path; without them, the functions are shown by their numbers alone. */
static void read_names(const char *path)
{
    FILE *file = fopen(path, "rb");

    if(!file) return;

    fseek(file, 0, SEEK_END);

    long length = ftell(file);

    fseek(file, 0, SEEK_SET);
    names.data = length > 16 ? malloc((size_t)length) : NULL;

    // Another version of the file would be laid out otherwise: it is left alone.
    if(names.data && fread(names.data, 1, (size_t)length, file) == (size_t)length &&
       !memcmp(names.data, "DOS64IDS", 8) && get32(names.data + 8) == 1)
    {
        names.length = (size_t)length;

        for(uint32_t i = 0; i < get32(names.data + 12) && 16 + (i + 1) * 16 <= names.length; i++)
        {
            const uint8_t *entry = names.data + 16 + i * 16;
            uint32_t       kind = get32(entry), count = get32(entry + 4), offset = get32(entry + 8);
            uint32_t       size = get32(entry + 12);

            if(kind < IDS_KINDS && (uint64_t)offset + (uint64_t)count * size <= names.length)
            {
                names.sections[kind].records = names.data + offset;
                names.sections[kind].count   = count;
                names.sections[kind].size    = size;
            }
        }
    }

    fclose(file);
}

/** The number a record's 4 bytes of key make, the first field the most significant, each field little-endian. */
static uint32_t record_key(int kind, const uint8_t *record)
{
    if(kind == IDS_PCI_CLASSES)
        return (uint32_t)record[0] << 24 | (uint32_t)record[1] << 16 | (uint32_t)record[2] << 8 | record[3];

    return get16(record) << 16 | get16(record + 2);
}

/** The name of the record of @p kind whose key is @p key, by a binary search; NULL when there is none. */
static const char *find(int kind, uint32_t key)
{
    uint32_t low = 0, high = names.sections[kind].count, size = names.sections[kind].size;

    while(low < high && size >= 8)
    {
        uint32_t       middle = low + (high - low) / 2;
        const uint8_t *record = names.sections[kind].records + (size_t)middle * size;
        uint32_t       found  = record_key(kind, record);

        if(found == key)
        {
            uint32_t offset = get32(record + size - 4);

            return offset < names.sections[IDS_STRINGS].count
                       ? (const char *)names.sections[IDS_STRINGS].records + offset
                       : NULL;
        }

        if(found < key)
            low = middle + 1;
        else
            high = middle;
    }

    return NULL;
}

/** A class's name into @p text: its subclass's, or its own, then its interface's when it has one. */
static const char *class_name(char *text, size_t size, uint8_t class_code, uint8_t subclass, uint8_t prog_if)
{
    uint32_t    key   = (uint32_t)class_code << 24 | (uint32_t)subclass << 16;
    const char *name  = find(IDS_PCI_CLASSES, key | 2);
    const char *iface = find(IDS_PCI_CLASSES, key | (uint32_t)prog_if << 8 | 3);

    if(!name) name = find(IDS_PCI_CLASSES, (uint32_t)class_code << 24 | 1);

    snprintf(text, size, "%s%s%s", name ? name : "unknown class", iface ? ", " : "", iface ? iface : "");

    return text;
}

int main(int argc, char **argv)
{
    // The names are beside SYSINFO, in \DOS64 on the drive DOS64 started from, which COMSPEC names.
    char        path[260];
    const char *comspec = getenv("COMSPEC");

    if(argc > 1)
        snprintf(path, sizeof(path), "%s", argv[1]);
    else
        snprintf(path, sizeof(path), "%c:\\DOS64\\SYSINFO.IDS",
                 comspec && comspec[0] && comspec[1] == ':' ? comspec[0] : 'C');

    read_names(path);

    if(!names.length) printf("%s cannot be read: the functions are shown without their names.\n\n", path);

    static dos64_pci_config config;
    dos64_pci_function      f;
    char                    klass[160];
    unsigned                index;

    for(index = 0; dos64_get_pci_function(index, &f) >= 0; index++)
    {
        const char *vendor = find(IDS_PCI_VENDORS, (uint32_t)f.vendor_id << 16);
        const char *device = find(IDS_PCI_DEVICES, (uint32_t)f.vendor_id << 16 | f.device_id);

        printf("%04X:%02X:%02X.%u %04X:%04X rev %02X, class %02X%02X%02X: %s%s\n", f.segment, f.bus, f.device,
               f.function, f.vendor_id, f.device_id, f.revision, f.class_code, f.subclass, f.prog_if,
               names.length ? class_name(klass, sizeof(klass), f.class_code, f.subclass, f.prog_if) : "",
               f.claimed ? ", driven" : "");

        if(vendor || device) printf("  %s %s\n", vendor ? vendor : "Unknown vendor", device ? device : "");

        if(f.subsystem_vendor_id && f.subsystem_vendor_id != 0xFFFF)
            printf("  Subsystem %04X:%04X\n", f.subsystem_vendor_id, f.subsystem_id);

        if(dos64_get_pci_config(index, &config) < 0) continue;

        // The BARs the kernel sized; a 64-bit BAR takes two, the second of them shown as none.
        for(int b = 0; b < 6; b++)
        {
            const dos64_pci_bar *bar = &config.bars[b];

            if(!bar->size) continue;

            if(bar->io)
                printf("  BAR %d: I/O ports %04llX-%04llX\n", b, (unsigned long long)bar->address,
                       (unsigned long long)(bar->address + bar->size - 1));
            else
                printf("  BAR %d: memory %llX, %llu KB%s\n", b, (unsigned long long)bar->address,
                       (unsigned long long)(bar->size + 1023) / 1024, bar->prefetchable ? ", prefetchable" : "");
        }

        // Its interrupt pin, INTA# to INTD#, at offset 3Dh of the configuration space, and the line at 3Ch, which the
        // firmware routed it to.
        if(config.config[0x3D] >= 1 && config.config[0x3D] <= 4)
            printf("  Interrupt: pin INT%c#, line %u\n", 'A' + config.config[0x3D] - 1, config.config[0x3C]);
    }

    printf("%u PCI functions.\n", index);
    free(names.data);

    return 0;
}