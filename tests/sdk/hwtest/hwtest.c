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
 * @file hwtest.c
 * @brief HWTEST.EXE: lists the hardware DOS64's system calls describe (D174).
 *
 *     HWTEST [PCI | USB | ACPI]
 *
 * Every kind without an argument. Each ends with "HWTEST: passed", or "HWTEST: FAILED" when a call fails otherwise
 * than past the last, with exit code 0 or 1.
 */

#include <dos64/dos64.h>
#include <stdio.h>

static int pci(void)
{
    dos64_pci_function f;
    unsigned           i = 0;
    int64_t            r;

    for(; (r = dos64_get_pci_function(i, &f)) >= 0; i++)
        printf("PCI %02X:%02X.%u %04X:%04X class %02X%02X%02X subsystem %04X:%04X%s\n", f.bus, f.device, f.function,
               f.vendor_id, f.device_id, f.class_code, f.subclass, f.prog_if, f.subsystem_vendor_id, f.subsystem_id,
               f.claimed ? ", claimed" : "");

    printf("%u PCI functions\n", i);
    return r == -DOS64_E_NO_MORE_FILES ? 0 : 1;
}

static int usb(void)
{
    dos64_usb_device_info d;
    unsigned              i = 0;
    int64_t               r;

    for(; (r = dos64_get_usb_device(i, &d)) >= 0; i++)
    {
        printf("USB %s %04X:%04X class %02X speed %u%s; interfaces:", d.location, d.vendor_id, d.product_id,
               d.device_class, d.speed, d.claimed ? ", claimed" : "");

        for(unsigned k = 0; k < d.interface_count; k++)
            printf(" %u=%02X/%02X/%02X", d.interfaces[k].number, d.interfaces[k].interface_class,
                   d.interfaces[k].subclass, d.interfaces[k].protocol);

        printf("\n");
    }

    printf("%u USB devices\n", i);
    return r == -DOS64_E_NO_MORE_FILES ? 0 : 1;
}

static int acpi(void)
{
    dos64_acpi_device_info d;
    unsigned               i = 0;
    int64_t                r;

    for(; (r = dos64_get_acpi_device(i, &d)) >= 0; i++)
    {
        printf("ACPI %-24s %-8s status %02X", d.path, d.hid, (unsigned)d.status);

        for(unsigned k = 0; k < d.cid_count; k++) printf(" %s", d.cids[k]);

        printf("\n");
    }

    printf("%u ACPI devices\n", i);
    return r == -DOS64_E_NO_MORE_FILES ? 0 : 1;
}

int main(int argc, char **argv)
{
    int failed = 0;

    if(argc < 2 || !dos64_stricmp(argv[1], "PCI")) failed |= pci();

    if(argc < 2 || !dos64_stricmp(argv[1], "USB")) failed |= usb();

    if(argc < 2 || !dos64_stricmp(argv[1], "ACPI")) failed |= acpi();

    printf("HWTEST: %s\n", failed ? "FAILED" : "passed");
    return failed;
}