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
 * @file hwids.c
 * @brief A driver's hardware, read from its .SYS's .hwids section, and matched to the machine's (D175).
 *
 * The section holds records, each naming a table of the driver's by its address in the image as the file has it,
 * the image's base plus the table's RVA; the section table says where that RVA is in the file. Only the headers, the
 * section and the tables are read, through the caller's reader, as some .SYS files are megabytes long.
 */

#include <ctype.h>
#include <string.h>

#include <hwmatch/hwmatch.h>

#define SECTIONS_MAX 96
#define RECORDS_MAX  64

static uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t u32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint64_t u64(const uint8_t *p) { return u32(p) | (uint64_t)u32(p + 4) << 32; }

typedef struct
{
    char     name[9];
    uint32_t virtual_size, rva, raw_size, raw_offset;
} section;

/** The file offset of @p rva, and how many bytes of the section are in the file from there: false when none is. */
static bool file_offset(const section *sections, unsigned count, uint64_t rva, uint32_t *offset, uint32_t *available)
{
    for(unsigned i = 0; i < count; i++)
    {
        const section *s = &sections[i];

        if(rva >= s->rva && rva < (uint64_t)s->rva + s->raw_size)
        {
            *offset    = s->raw_offset + (uint32_t)(rva - s->rva);
            *available = s->raw_size - (uint32_t)(rva - s->rva);
            return true;
        }
    }

    return false;
}

/** Whether all @p length bytes at @p p are zero, as a table's last entry is. */
static bool zeros(const uint8_t *p, size_t length)
{
    for(size_t i = 0; i < length; i++)
        if(p[i]) return false;

    return true;
}

unsigned hw_read_driver(hw_reader read, void *context, hw_match *out, unsigned max)
{
    uint8_t header[64], pe[24 + 240];

    if(!read(context, 0, header, sizeof(header)) || header[0] != 'M' || header[1] != 'Z') return 0;

    uint32_t at = u32(header + 0x3C);

    if(!read(context, at, pe, 24 + 112) || memcmp(pe, "PE\0\0", 4) || u16(pe + 24) != 0x20B) return 0;

    unsigned count       = u16(pe + 6);
    uint32_t table_start = at + 24 + u16(pe + 20);
    uint64_t image_base  = u64(pe + 24 + 24);
    section  sections[SECTIONS_MAX];
    int      hwids = -1;

    if(count > SECTIONS_MAX) count = SECTIONS_MAX;

    for(unsigned i = 0; i < count; i++)
    {
        uint8_t entry[40];

        if(!read(context, table_start + 40 * i, entry, sizeof(entry))) return 0;

        memcpy(sections[i].name, entry, 8);
        sections[i].name[8]      = '\0';
        sections[i].virtual_size = u32(entry + 8);
        sections[i].rva          = u32(entry + 12);
        sections[i].raw_size     = u32(entry + 16);
        sections[i].raw_offset   = u32(entry + 20);

        if(!strcmp(sections[i].name, ".hwids")) hwids = (int)i;
    }

    if(hwids < 0) return 0;

    // The records: 24 bytes each, the section's own size of them.
    uint8_t  records[RECORDS_MAX * 24];
    uint32_t size = sections[hwids].virtual_size < sections[hwids].raw_size ? sections[hwids].virtual_size
                                                                            : sections[hwids].raw_size;

    if(size > sizeof(records)) size = sizeof(records);

    if(!read(context, sections[hwids].raw_offset, records, size)) return 0;

    unsigned found = 0;

    for(uint32_t r = 0; r + 24 <= size && found < max; r += 24)
    {
        const uint8_t *record = records + r;
        uint16_t       kind = u16(record + 4), entry_size = u16(record + 6);
        uint32_t       entries = u32(record + 8), offset, available;
        uint64_t       address = u64(record + 16);

        if(u32(record) != DOS64_HWIDS_MAGIC || kind < DOS64_HWIDS_PCI || kind > DOS64_HWIDS_ACPI || !entry_size ||
           entry_size > 256 || address < image_base ||
           !file_offset(sections, count, address - image_base, &offset, &available))
            continue;

        for(uint32_t e = 0; e < entries && found < max && (e + 1) * entry_size <= available; e++)
        {
            uint8_t   entry[256];
            hw_match *m = &out[found];

            if(!read(context, offset + e * entry_size, entry, entry_size) || zeros(entry, entry_size)) continue;

            memset(m, 0, sizeof(*m));
            m->kind = kind;

            switch(kind)
            {
                case DOS64_HWIDS_PCI:
                    if(entry_size < 24) continue;

                    m->pci.vendor     = u32(entry);
                    m->pci.device     = u32(entry + 4);
                    m->pci.subvendor  = u32(entry + 8);
                    m->pci.subdevice  = u32(entry + 12);
                    m->pci.class_code = u32(entry + 16);
                    m->pci.class_mask = u32(entry + 20);
                    break;
                case DOS64_HWIDS_USB_ID:
                    if(entry_size < 4) continue;

                    m->usb.vendor  = u16(entry);
                    m->usb.product = u16(entry + 2);
                    break;
                case DOS64_HWIDS_USB_CLASS:
                    if(entry_size < 3) continue;

                    m->usb_class.interface_class = entry[0];
                    m->usb_class.subclass        = entry[1];
                    m->usb_class.protocol        = entry[2];
                    break;
                default:
                    memcpy(m->acpi, entry, entry_size < sizeof(m->acpi) ? entry_size : sizeof(m->acpi));
                    m->acpi[sizeof(m->acpi) - 1] = '\0';
                    break;
            }

            found++;
        }
    }

    return found;
}

static bool id_fits(uint32_t want, uint32_t have) { return want == DOS64_HWIDS_ANY || want == have; }

bool hw_fits_pci(const hw_match *match, const dos64_pci_function *f)
{
    if(match->kind != DOS64_HWIDS_PCI) return false;

    const dos64_pci_match *m     = &match->pci;
    uint32_t               klass = (uint32_t)f->class_code << 16 | (uint32_t)f->subclass << 8 | f->prog_if;

    return id_fits(m->vendor, f->vendor_id) && id_fits(m->device, f->device_id) &&
           id_fits(m->subvendor, f->subsystem_vendor_id) && id_fits(m->subdevice, f->subsystem_id) &&
           ((klass ^ m->class_code) & m->class_mask) == 0;
}

bool hw_fits_usb(const hw_match *match, const dos64_usb_device_info *d)
{
    if(match->kind == DOS64_HWIDS_USB_ID)
        return match->usb.vendor == d->vendor_id && match->usb.product == d->product_id;

    if(match->kind != DOS64_HWIDS_USB_CLASS) return false;

    for(unsigned i = 0; i < d->interface_count && i < DOS64_USB_INTERFACES; i++)
        if(d->interfaces[i].interface_class == match->usb_class.interface_class &&
           d->interfaces[i].subclass == match->usb_class.subclass &&
           d->interfaces[i].protocol == match->usb_class.protocol)
            return true;

    return false;
}

static bool same(const char *a, const char *b)
{
    for(; *a && *b; a++, b++)
        if(toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;

    return !*a && !*b;
}

bool hw_fits_acpi(const hw_match *match, const dos64_acpi_device_info *d)
{
    // A device that its _STA says is not there is not.
    if(match->kind != DOS64_HWIDS_ACPI || !(d->status & 1)) return false;

    if(same(match->acpi, d->hid)) return true;

    for(uint32_t i = 0; i < d->cid_count && i < DOS64_ACPI_CIDS; i++)
        if(same(match->acpi, d->cids[i])) return true;

    return false;
}