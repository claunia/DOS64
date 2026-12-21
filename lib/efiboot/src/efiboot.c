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
 * @file efiboot.c
 * @brief UEFI boot entries for SYS and SETUP: the Boot#### load option of a volume, BootOrder, and listing them.
 *
 * A volume's entry is a short-form device path, as the UEFI specification allows: its partition, by number, place and
 * the disk's MBR signature or the partition's GPT GUID, then the loader's path. The firmware finds the disk by that
 * signature wherever it is attached.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <efiboot/efiboot.h>

#define LOAD_OPTION_ACTIVE 0x00000001
#define VARIABLE_ACCESS    0x00000007  ///< Non-volatile, boot service and runtime access.
#define MAX_OPTION         4096
#define MAX_ORDER          256

static const dos64_guid global = {
    0x8BE4DF61, 0x93CA, 0x11D2, {0xAA, 0x0D, 0x00, 0xE0, 0x98, 0x03, 0x2B, 0x8C}
};

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
}

static void put64(uint8_t *p, uint64_t v)
{
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
}

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }

/** Writes @p text as UTF-16, ended by a zero; the bytes written. */
static size_t put_utf16(uint8_t *p, const char *text)
{
    size_t n = 0;

    for(; *text; text++, n += 2) put16(p + n, (uint8_t)*text);

    put16(p + n, 0);
    return n + 2;
}

/** The device path of the loader on @p where: the partition, the file, the end. Its length. */
static size_t device_path(uint8_t *p, const efiboot_partition *where)
{
    // Hard drive media node.
    memset(p, 0, 42);
    p[0] = 0x04;
    p[1] = 0x01;
    put16(p + 2, 42);
    put32(p + 4, where->number);
    put64(p + 8, where->first);
    put64(p + 16, where->sectors);
    memcpy(p + 24, where->signature, 16);
    p[40] = where->gpt ? 2 : 1;
    p[41] = where->gpt ? 2 : 1;

    // File path node.
    size_t   name = put_utf16(p + 46, where->own_directory ? EFIBOOT_OWN_LOADER_PATH : EFIBOOT_LOADER_PATH);
    uint8_t *file = p + 42;

    file[0] = 0x04;
    file[1] = 0x04;
    put16(file + 2, (uint16_t)(4 + name));

    // End of the whole path.
    uint8_t *end = file + 4 + name;

    end[0] = 0x7F;
    end[1] = 0xFF;
    put16(end + 2, 4);

    return (size_t)(end + 4 - p);
}

bool efiboot_is_dos64_loader(const uint8_t *data, size_t size)
{
    static const char mark[] = "\\EFI\\DOS64\\LOADER.INI";
    const size_t      length = sizeof(mark) - 1;

    // The path as the loader has it, in UTF-16.
    for(size_t at = 0; data && at + length * 2 <= size; at++)
    {
        size_t i = 0;

        while(i < length && data[at + i * 2] == (uint8_t)mark[i] && !data[at + i * 2 + 1]) i++;

        if(i == length) return true;
    }

    return false;
}

/** Reads Boot@p number; its size, or -1. */
static long read_option(uint16_t number, uint8_t *option, size_t size)
{
    char     name[16];
    uint32_t attributes;

    snprintf(name, sizeof(name), "Boot%04X", number);

    int64_t got = dos64_uefi_get_variable(name, &global, &attributes, option, size);

    return got < 6 ? -1 : (long)got;
}

/** The description of a load option, as ASCII, and where its device path starts. */
static const uint8_t *option_parts(const uint8_t *option, long size, char *description, size_t room)
{
    size_t n  = 0;
    long   at = 6;

    for(; at + 1 < size && get16(option + at); at += 2)
        if(n + 1 < room) description[n++] = (char)(get16(option + at) < 0x80 ? get16(option + at) : '?');

    description[n] = '\0';
    return at + 2 <= size ? option + at + 2 : NULL;
}

/** True when the option's path is the loader on @p where: the same partition, the same file. */
static bool same_place(const uint8_t *option, long size, const efiboot_partition *where)
{
    char           description[128];
    const uint8_t *path = option_parts(option, size, description, sizeof(description));
    uint8_t        mine[256];

    if(!path) return false;

    size_t length = device_path(mine, where), have = (size_t)(option + size - path);

    // The partition's identity and place, and the file, in the same short form.
    return have >= length && get16(option + 4) == length && !memcmp(path + 4, mine + 4, 38) &&
           !memcmp(path + 42, mine + 42, length - 42);
}

static int read_order(uint16_t *order)
{
    uint8_t  bytes[MAX_ORDER * 2];
    uint32_t attributes;
    int64_t  got = dos64_uefi_get_variable("BootOrder", &global, &attributes, bytes, sizeof(bytes));

    if(got < 0) return 0;

    for(int64_t i = 0; i < got / 2; i++) order[i] = get16(bytes + i * 2);

    return (int)(got / 2);
}

static bool write_order(const uint16_t *order, int count)
{
    uint8_t bytes[MAX_ORDER * 2];

    for(int i = 0; i < count; i++) put16(bytes + i * 2, order[i]);

    return dos64_uefi_set_variable("BootOrder", &global, VARIABLE_ACCESS, bytes, (size_t)count * 2) >= 0;
}

bool efiboot_set_default(uint16_t number)
{
    uint16_t order[MAX_ORDER];
    int      count = read_order(order), at = 0;
    uint8_t  option[MAX_OPTION];

    if(read_option(number, option, sizeof(option)) < 0) return false;

    while(at < count && order[at] != number) at++;

    // First in the order, taken from where it was.
    if(at == count && count < MAX_ORDER) count++;

    memmove(order + 1, order, (size_t)at * sizeof(uint16_t));
    order[0] = number;
    return write_order(order, count);
}

bool efiboot_install(const efiboot_partition *where, const char *description, bool make_default, uint16_t *number)
{
    uint8_t  option[MAX_OPTION];
    uint16_t order[MAX_ORDER];
    int      count       = read_order(order);
    long     free_number = -1;

    *number = 0xFFFF;

    // The entry already there for this volume, or the first number not in use.
    for(uint32_t n = 0; n <= 0xFFFF && *number == 0xFFFF; n++)
    {
        long size = read_option((uint16_t)n, option, sizeof(option));

        if(size < 0)
        {
            if(free_number < 0) free_number = (long)n;

            // Past the numbers in use: entries are numbered from 0, so a long gap means the rest are free.
            if(n > 0x100 && free_number >= 0) break;

            continue;
        }

        if(same_place(option, size, where)) *number = (uint16_t)n;
    }

    if(*number == 0xFFFF)
    {
        if(free_number < 0) return false;

        *number = (uint16_t)free_number;
    }

    size_t at = 6;

    put32(option, LOAD_OPTION_ACTIVE);
    at += put_utf16(option + at, description);

    size_t length = device_path(option + at, where);

    put16(option + 4, (uint16_t)length);
    at += length;

    char name[16];

    snprintf(name, sizeof(name), "Boot%04X", *number);

    if(dos64_uefi_set_variable(name, &global, VARIABLE_ACCESS, option, at) < 0) return false;

    // In the order: first with /DEFAULT, else last when it is new.
    bool listed = false;

    for(int i = 0; i < count; i++) listed = listed || order[i] == *number;

    if(make_default) return efiboot_set_default(*number);

    if(!listed && count < MAX_ORDER)
    {
        order[count++] = *number;
        return write_order(order, count);
    }

    return true;
}

/** What a device path is, in a few words: the partition and file, or its first node's kind. */
static void describe_path(const uint8_t *path, long size, char *out, size_t room)
{
    snprintf(out, room, "(other device)");

    if(size < 4) return;

    if(path[0] == 0x04 && path[1] == 0x01 && size >= 42)
    {
        char     file[64] = "";
        size_t   n        = 0;
        uint32_t number   = get32(path + 4);

        // The file node after it, when there is one.
        if(size >= 46 && path[42] == 0x04 && path[43] == 0x04)
            for(long at = 46; at + 1 < 42 + get16(path + 44) && get16(path + at) && n + 1 < sizeof(file); at += 2)
                file[n++] = (char)get16(path + at);

        file[n] = '\0';

        // The file's name alone: it is nearly always in \EFI\BOOT.
        const char *base = strrchr(file, '\\') ? strrchr(file, '\\') + 1 : file;

        if(path[41] == 1)
            snprintf(out, room, "MBR %08X #%u %s", get32(path + 24), number, base);
        else
            snprintf(out, room, "GPT #%u %s", number, base);
    }
    else if(path[0] == 0x01)
        snprintf(out, room, "(hardware device)");
    else if(path[0] == 0x02)
        snprintf(out, room, "(firmware device)");
    else if(path[0] == 0x03)
        snprintf(out, room, "(%s)",
                 path[1] == 0x12   ? "SATA disk"
                 : path[1] == 0x05 ? "USB device"
                                   : "messaging device");
    else if(path[0] == 0x04)
        snprintf(out, room, "(%s)", path[1] == 0x07 ? "firmware volume" : path[1] == 0x06 ? "firmware file" : "media");
    else if(path[0] == 0x05)
        snprintf(out, room, "(BIOS boot device)");
}

void efiboot_list(void)
{
    uint16_t order[MAX_ORDER];
    int      count = read_order(order);
    uint8_t  option[MAX_OPTION];

    if(!count)
    {
        printf("There are no UEFI boot entries\n");
        return;
    }

    printf("UEFI boot entries, in the order the firmware tries them:\n\n");

    for(int i = 0; i < count; i++)
    {
        long size = read_option(order[i], option, sizeof(option));
        char description[128], where[128];

        if(size < 0) continue;

        const uint8_t *path = option_parts(option, size, description, sizeof(description));

        describe_path(path, path ? (long)(option + size - path) : 0, where, sizeof(where));
        printf("%c Boot%04X%c %-24.24s %.40s\n", i ? ' ' : '>', order[i],
               get32(option) & LOAD_OPTION_ACTIVE ? ' ' : '-', description, where);
    }

    printf("\n> is the default; - marks an entry the firmware passes over.\n");
}