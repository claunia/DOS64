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
 * @file ids.c
 * @brief SYSINFO's PCI and USB names: SYSINFO.IDS read whole, and its sorted tables searched by key.
 *
 * tools/ids/mkids.py describes the file: a header, a table of sections, each a sorted table of records of a key and
 * the offset of a name, and the strings.
 */

#include "ids.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum
{
    PCI_VENDORS = 1,
    PCI_DEVICES,
    PCI_SUBSYSTEMS,
    PCI_CLASSES,
    USB_VENDORS,
    USB_PRODUCTS,
    USB_CLASSES,
    VERSIONS,
    STRINGS,
    NOTICES,
    KINDS,
};

typedef struct
{
    const uint8_t *records;
    uint32_t       count, size;
} section;

struct ids
{
    uint8_t    *data;
    size_t      length;
    section     sections[KINDS];
    const char *strings;
    uint32_t    strings_length;
};

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

ids *ids_open(const char *path)
{
    FILE *f = fopen(path, "rb");

    if(!f) return NULL;

    ids *db = calloc(1, sizeof(ids));

    if(db && !fseek(f, 0, SEEK_END))
    {
        long length = ftell(f);

        if(length > 16 && !fseek(f, 0, SEEK_SET) && (db->data = malloc((size_t)length)) &&
           fread(db->data, 1, (size_t)length, f) == (size_t)length)
            db->length = (size_t)length;
    }

    fclose(f);

    if(!db || !db->length || memcmp(db->data, "DOS64IDS", 8) || get32(db->data + 8) != 1)
    {
        ids_close(db);
        return NULL;
    }

    uint32_t count = get32(db->data + 12);

    for(uint32_t i = 0; i < count && 16 + (i + 1) * 16 <= db->length; i++)
    {
        const uint8_t *e    = db->data + 16 + i * 16;
        uint32_t       kind = get32(e), n = get32(e + 4), offset = get32(e + 8), size = get32(e + 12);

        if(kind && kind < KINDS && size && (uint64_t)offset + (uint64_t)n * size <= db->length)
            db->sections[kind] = (section){db->data + offset, n, size};
    }

    db->strings        = (const char *)db->sections[STRINGS].records;
    db->strings_length = db->sections[STRINGS].count;

    // The strings end with a NUL, so that a name read never runs past them.
    if(!db->strings || !db->strings_length || db->strings[db->strings_length - 1])
    {
        ids_close(db);
        return NULL;
    }

    return db;
}

void ids_close(ids *db)
{
    if(!db) return;

    free(db->data);
    free(db);
}

static const char *string(const ids *db, uint32_t offset)
{ return offset < db->strings_length ? db->strings + offset : NULL; }

/** The name of the record whose key, its first @p key_bytes bytes, is @p key, by binary search. */
static const char *find(const ids *db, int kind, const uint8_t *key, size_t key_bytes)
{
    const section *s   = &db->sections[kind];
    uint32_t       low = 0, high = s->count;

    while(low < high)
    {
        uint32_t       middle = low + (high - low) / 2;
        const uint8_t *r      = s->records + (size_t)middle * s->size;
        int            order  = 0;

        // Keys compare as the numbers they are: their fields from the first, each little-endian.
        for(size_t at = 0; at < key_bytes && !order;)
        {
            size_t   width = kind == PCI_CLASSES || kind == USB_CLASSES ? 1 : 2;
            uint32_t a = width == 1 ? r[at] : get16(r + at), b = width == 1 ? key[at] : get16(key + at);

            order = a < b ? -1 : a > b;
            at += width;
        }

        if(!order) return string(db, get32(r + s->size - 4));

        if(order < 0)
            low = middle + 1;
        else
            high = middle;
    }

    return NULL;
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

const char *ids_pci_version(const ids *db)
{
    const section *s = &db->sections[VERSIONS];

    return s->count > 0 ? string(db, get32(s->records)) : "";
}

const char *ids_usb_version(const ids *db)
{
    const section *s = &db->sections[VERSIONS];

    return s->count > 1 ? string(db, get32(s->records + s->size)) : "";
}

const char *ids_notice(const ids *db, bool usb)
{
    const section *s = &db->sections[NOTICES];

    return s->count > (usb ? 1u : 0u) ? string(db, get32(s->records + (usb ? s->size : 0))) : "";
}

const char *ids_pci_vendor(const ids *db, uint16_t vendor)
{
    uint8_t key[4] = {0};

    put16(key, vendor);
    return find(db, PCI_VENDORS, key, 4);
}

const char *ids_pci_device(const ids *db, uint16_t vendor, uint16_t device)
{
    uint8_t key[4];

    put16(key, vendor);
    put16(key + 2, device);
    return find(db, PCI_DEVICES, key, 4);
}

const char *ids_pci_subsystem(const ids *db, uint16_t vendor, uint16_t device, uint16_t subsystem_vendor,
                              uint16_t subsystem)
{
    uint8_t key[8];

    put16(key, vendor);
    put16(key + 2, device);
    put16(key + 4, subsystem_vendor);
    put16(key + 6, subsystem);
    return find(db, PCI_SUBSYSTEMS, key, 8);
}

/** A class's three names, by its three levels' keys. */
static void class_names(const ids *db, int kind, uint8_t a, uint8_t b, uint8_t c, const char **first,
                        const char **second, const char **third)
{
    uint8_t key[4] = {a, 0, 0, 1};

    *first  = find(db, kind, key, 4);
    key[1]  = b;
    key[3]  = 2;
    *second = find(db, kind, key, 4);
    key[2]  = c;
    key[3]  = 3;
    *third  = find(db, kind, key, 4);
}

void ids_pci_class(const ids *db, uint8_t class_code, uint8_t subclass, uint8_t prog_if, const char **class_name,
                   const char **subclass_name, const char **interface_name)
{ class_names(db, PCI_CLASSES, class_code, subclass, prog_if, class_name, subclass_name, interface_name); }

const char *ids_usb_vendor(const ids *db, uint16_t vendor)
{
    uint8_t key[4] = {0};

    put16(key, vendor);
    return find(db, USB_VENDORS, key, 4);
}

const char *ids_usb_product(const ids *db, uint16_t vendor, uint16_t product)
{
    uint8_t key[4];

    put16(key, vendor);
    put16(key + 2, product);
    return find(db, USB_PRODUCTS, key, 4);
}

void ids_usb_class(const ids *db, uint8_t class_code, uint8_t subclass, uint8_t protocol, const char **class_name,
                   const char **subclass_name, const char **protocol_name)
{ class_names(db, USB_CLASSES, class_code, subclass, protocol, class_name, subclass_name, protocol_name); }