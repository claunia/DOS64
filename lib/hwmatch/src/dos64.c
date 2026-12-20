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
 * @file dos64.c
 * @brief The drivers in a directory and the hardware the kernel lists, read on DOS64.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <hwmatch/hwmatch.h>

static bool read_at(void *context, uint32_t offset, void *buffer, uint32_t length)
{
    FILE *file = context;

    return fseek(file, (long)offset, SEEK_SET) == 0 && fread(buffer, 1, length, file) == length;
}

static int by_name(const void *a, const void *b)
{ return strcmp(((const hw_driver *)a)->name, ((const hw_driver *)b)->name); }

void hw_catalog_read(hw_catalog *catalog, const char *directory)
{
    char            pattern[300];
    dos64_find_data data;

    memset(catalog, 0, sizeof(*catalog));
    snprintf(pattern, sizeof(pattern), "%s\\*.SYS", directory);

    int64_t search = dos64_find_first(pattern, 0, &data);

    for(bool more = search >= 0; more && catalog->driver_count < HW_DRIVERS; more = dos64_find_next(search, &data) >= 0)
    {
        char  path[300];
        FILE *file;

        snprintf(path, sizeof(path), "%s\\%s", directory, data.name);

        if(!(file = fopen(path, "rb"))) continue;

        hw_catalog_add(catalog, data.name, read_at, file);
        fclose(file);
    }

    if(search >= 0) dos64_find_close(search);

    // The matches stay where they are: each driver keeps its own first and count.
    qsort(catalog->drivers, catalog->driver_count, sizeof(catalog->drivers[0]), by_name);

    while(catalog->pci_count < HW_HARDWARE &&
          dos64_get_pci_function(catalog->pci_count, &catalog->pci[catalog->pci_count]) >= 0)
        catalog->pci_count++;

    while(catalog->usb_count < HW_DEVICES &&
          dos64_get_usb_device(catalog->usb_count, &catalog->usb[catalog->usb_count]) >= 0)
        catalog->usb_count++;

    while(catalog->acpi_count < HW_HARDWARE &&
          dos64_get_acpi_device(catalog->acpi_count, &catalog->acpi[catalog->acpi_count]) >= 0)
        catalog->acpi_count++;
}