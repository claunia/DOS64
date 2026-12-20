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
 * @file catalog.c
 * @brief The drivers that declare hardware, and the hardware of the machine each fits.
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <hwmatch/hwmatch.h>

bool hw_catalog_add(hw_catalog *catalog, const char *name, hw_reader read, void *context)
{
    if(catalog->driver_count >= HW_DRIVERS || strlen(name) >= sizeof(catalog->drivers[0].name)) return false;

    unsigned count =
        hw_read_driver(read, context, catalog->matches + catalog->match_count, HW_MATCHES - catalog->match_count);

    if(!count) return false;

    hw_driver *d = &catalog->drivers[catalog->driver_count++];

    for(size_t i = 0; i <= strlen(name); i++) d->name[i] = (char)toupper((unsigned char)name[i]);

    d->first = catalog->match_count;
    d->count = count;
    d->usb   = true;

    for(unsigned i = 0; i < count; i++)
        if(catalog->matches[d->first + i].kind != DOS64_HWIDS_USB_ID &&
           catalog->matches[d->first + i].kind != DOS64_HWIDS_USB_CLASS)
            d->usb = false;

    catalog->match_count += count;

    return true;
}

int hw_catalog_find(const hw_catalog *catalog, const char *name)
{
    for(unsigned i = 0; i < catalog->driver_count; i++)
    {
        const char *a = catalog->drivers[i].name, *b = name;

        while(*a && toupper((unsigned char)*a) == toupper((unsigned char)*b)) a++, b++;

        if(!*a && !*b) return (int)i;
    }

    return -1;
}

static const char *pci_kind(const dos64_pci_function *f)
{
    switch(f->class_code)
    {
        case 0x02:
            return "network";
        case 0x04:
            return f->subclass == 0x03 ? "HD Audio" : f->subclass == 0x01 ? "audio" : "multimedia";
        case 0x0C:
            return f->subclass == 0x03 ? "USB" : "serial bus";
        case 0x08:
            return f->subclass == 0x80 ? "system" : "system peripheral";
        default:
            return "device";
    }
}

bool hw_catalog_fits(const hw_catalog *catalog, unsigned driver, char *out, size_t size)
{
    const hw_driver *d = &catalog->drivers[driver];

    for(unsigned m = d->first; m < d->first + d->count; m++)
    {
        const hw_match *match = &catalog->matches[m];

        for(unsigned i = 0; i < catalog->pci_count; i++)
            if(hw_fits_pci(match, &catalog->pci[i]))
            {
                const dos64_pci_function *f = &catalog->pci[i];

                snprintf(out, size, "PCI %02X:%02X.%u %04X:%04X, %s", f->bus, f->device, f->function, f->vendor_id,
                         f->device_id, pci_kind(f));
                return true;
            }

        for(unsigned i = 0; i < catalog->usb_count; i++)
            if(hw_fits_usb(match, &catalog->usb[i]))
            {
                const dos64_usb_device_info *u = &catalog->usb[i];

                snprintf(out, size, "USB %04X:%04X at %s", u->vendor_id, u->product_id, u->location);
                return true;
            }

        for(unsigned i = 0; i < catalog->acpi_count; i++)
            if(hw_fits_acpi(match, &catalog->acpi[i]))
            {
                snprintf(out, size, "ACPI %s, %s", catalog->acpi[i].hid, catalog->acpi[i].path);
                return true;
            }
    }

    return false;
}