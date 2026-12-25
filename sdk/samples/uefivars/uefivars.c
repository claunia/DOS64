// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file uefivars.c
 * @brief The firmware's UEFI variables, through its runtime services: each with its vendor's GUID, its size and its
 * attributes, then one read and shown in hexadecimal; BootOrder, the boot entries in the order the firmware tries
 * them, with each entry's description.
 *
 * UEFIVARS lists them and shows BootOrder; UEFIVARS name shows the variable of that name instead.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

/** UEFI's global variables' vendor, 8BE4DF61-93CA-11D2-AA0D-00E098032B8C, which BootOrder and Boot#### have. */
static const dos64_guid global = {
    0x8BE4DF61, 0x93CA, 0x11D2, {0xAA, 0x0D, 0x00, 0xE0, 0x98, 0x03, 0x2B, 0x8C}
};

static uint8_t value[65536];  ///< A variable's value: the largest the program reads.

/** Prints @p guid as it is written. */
static void print_guid(const dos64_guid *g)
{
    printf("%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X", g->data1, g->data2, g->data3, g->data4[0], g->data4[1],
           g->data4[2], g->data4[3], g->data4[4], g->data4[5], g->data4[6], g->data4[7]);
}

/** Shows @p size bytes of @p data, 16 to a line, with their characters. */
static void dump(const uint8_t *data, size_t size)
{
    for(size_t line = 0; line < size; line += 16)
    {
        printf("  %04zX ", line);

        for(size_t i = line; i < line + 16; i++)
            if(i < size)
                printf(" %02X", data[i]);
            else
                printf("   ");

        printf("  ");

        for(size_t i = line; i < line + 16 && i < size; i++) putchar(data[i] >= 32 && data[i] < 127 ? data[i] : '.');

        printf("\n");
    }
}

/** BootOrder's entries, each with the description its Boot#### variable starts with, after its attributes. */
static void show_boot_order(const uint8_t *order, size_t size)
{
    printf("The firmware tries the boot entries in this order:\n");

    for(size_t i = 0; i + 1 < size; i += 2)
    {
        unsigned number = (unsigned)(order[i] | order[i + 1] << 8);
        char     name[16];
        uint8_t  entry[1024];

        snprintf(name, sizeof(name), "Boot%04X", number);

        int64_t length = dos64_uefi_get_variable(name, &global, NULL, entry, sizeof(entry));

        printf("  %s: ", name);

        // An EFI_LOAD_OPTION: 4 bytes of attributes, 2 of the device path's length, then the description in UTF-16,
        // shown here as far as it is ASCII.
        for(int64_t at = 6; at + 1 < length && (entry[at] || entry[at + 1]); at += 2)
            putchar(entry[at + 1] || entry[at] >= 127 ? '?' : entry[at]);

        printf("\n");
    }
}

int main(int argc, char **argv)
{
    char       name[256] = "";
    dos64_guid vendor, wanted_vendor = global;
    unsigned   count = 0;
    int        found = 0;
    int64_t    result;

    const char *wanted = argc > 1 ? argv[1] : "BootOrder";

    printf("Name                             Vendor                                 Size  Attributes\n");

    // An empty name asks for the first variable; each call replaces the name and the vendor with the next one's.
    memset(&vendor, 0, sizeof(vendor));

    while((result = dos64_uefi_next_variable(name, sizeof(name), &vendor)) >= 0)
    {
        uint32_t attributes = 0;
        int64_t  size       = dos64_uefi_get_variable(name, &vendor, &attributes, value, sizeof(value));

        printf("%-32s ", name);
        print_guid(&vendor);

        if(size >= 0)
            printf(" %5lld  %s%s%s\n", (long long)size, attributes & DOS64_UEFI_NON_VOLATILE ? "NV " : "",
                   attributes & DOS64_UEFI_BOOT_SERVICE ? "BS " : "", attributes & DOS64_UEFI_RUNTIME ? "RT" : "");
        else
            printf("  cannot be read: error %lld\n", (long long)-size);

        // The variable to show is the first of its name, whoever its vendor.
        if(!found && !dos64_stricmp(name, wanted))
        {
            wanted_vendor = vendor;
            found         = 1;
        }

        count++;
    }

    if(result != -DOS64_E_NO_MORE_FILES && !count)
    {
        printf("The variables cannot be read: error %lld. LOADER.INI's runtime=off leaves the firmware's runtime "
               "services out.\n",
               (long long)-result);
        return 1;
    }

    printf("%u variables.\n\n", count);

    uint32_t attributes = 0;
    int64_t  size       = dos64_uefi_get_variable(wanted, &wanted_vendor, &attributes, value, sizeof(value));

    if(size < 0)
    {
        printf("There is no variable %s.\n", wanted);
        return 1;
    }

    printf("%s, of ", wanted);
    print_guid(&wanted_vendor);
    printf(", %lld bytes:\n", (long long)size);
    dump(value, (size_t)size);

    if(!dos64_stricmp(wanted, "BootOrder") && !memcmp(&wanted_vendor, &global, sizeof(global)))
        show_boot_order(value, (size_t)size);

    return 0;
}