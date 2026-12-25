// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file smbios.c
 * @brief The machine, as its firmware describes it in SMBIOS: its maker, model and serial number, its BIOS, its board
 * and chassis, its processors and its memory slots, read from the structure table, as the DMTF's SMBIOS
 * specification lays it out.
 *
 * SMBIOS shows them; SMBIOS /A lists every structure of the table too, with its type and size.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

/*
 * Each structure starts with its type, its length and its handle, then the rest of its formatted part; after that come
 * its strings, each ending with a zero and the last with two, which the formatted part names by their number, from 1,
 * 0 for none. Type 127 ends the table.
 */
typedef struct
{
    const uint8_t *data;     ///< Its formatted part, from its type.
    unsigned       length;   ///< Of the formatted part.
    const char    *strings;  ///< Its first string.
} structure;

/** String number @p number of @p s, or "" for none. */
static const char *string(const structure *s, unsigned number)
{
    const char *at = s->strings;

    if(!number) return "";

    while(--number && *at) at += strlen(at) + 1;

    return at;
}

/** String @p number named at offset @p offset of @p s, "" when the structure is too short to have it. */
static const char *field_string(const structure *s, unsigned offset)
{ return offset < s->length ? string(s, s->data[offset]) : ""; }

/** @p text, or "none" when it is empty, as firmware leaves strings it has nothing for. */
static const char *or_none(const char *text) { return text[0] ? text : "none"; }

static unsigned byte(const structure *s, unsigned offset) { return offset < s->length ? s->data[offset] : 0; }

static unsigned word(const structure *s, unsigned offset)
{ return offset + 1 < s->length ? (unsigned)(s->data[offset] | s->data[offset + 1] << 8) : 0; }

static uint32_t dword(const structure *s, unsigned offset)
{ return offset + 3 < s->length ? (uint32_t)word(s, offset) | (uint32_t)word(s, offset + 2) << 16 : 0; }

static void show(const structure *s)
{
    switch(s->data[0])
    {
        case 0:
            printf("BIOS:      %s, version %s, of %s\n", field_string(s, 4), field_string(s, 5), field_string(s, 8));
            break;
        case 1:
        {
            const uint8_t *u = s->data + 8;

            printf("System:    %s %s, version %s\n", field_string(s, 4), field_string(s, 5), field_string(s, 6));
            printf("           serial number %s\n", or_none(field_string(s, 7)));

            // Its UUID, the first three fields little-endian since SMBIOS 2.6.
            if(s->length >= 0x18)
                printf("           UUID %02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X\n", u[3],
                       u[2], u[1], u[0], u[5], u[4], u[7], u[6], u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
            break;
        }
        case 2:
            printf("Board:     %s %s, version %s, serial number %s\n", field_string(s, 4), field_string(s, 5),
                   field_string(s, 6), or_none(field_string(s, 7)));
            break;
        case 3:
            printf("Chassis:   %s, type %u, serial number %s\n", field_string(s, 4), byte(s, 5) & 0x7F,
                   or_none(field_string(s, 7)));
            break;
        case 4:
            // A socket without a processor has its status, at 18h, without bit 6.
            if(!(byte(s, 0x18) & 0x40))
                printf("Processor: %s, empty\n", field_string(s, 4));
            else
                printf("Processor: %s, %s %s, %u MHz of %u, %u cores, %u threads\n", field_string(s, 4),
                       field_string(s, 7), field_string(s, 0x10), word(s, 0x16), word(s, 0x14), byte(s, 0x23),
                       byte(s, 0x25));
            break;
        case 17:
        {
            // Its size in MB, or KB with bit 15; 7FFFh sends to the extended size, in MB, at 1Ch.
            unsigned size = word(s, 0x0C);
            uint64_t mb   = size == 0x7FFF ? dword(s, 0x1C) : size & 0x8000 ? (size & 0x7FFF) / 1024 : size;

            // The slot: its own name, as "DIMM 0", and its bank's, which firmware may leave empty.
            const char *bank = field_string(s, 0x11);

            printf("Memory:    %s%s%s, ", field_string(s, 0x10), bank[0] ? " in " : "", bank);

            if(!size)
                printf("empty\n");
            else
                printf("%llu MB at %u MT/s, made by %s, part %s, serial number %s\n", (unsigned long long)mb,
                       word(s, 0x15), or_none(field_string(s, 0x17)), or_none(field_string(s, 0x1A)),
                       or_none(field_string(s, 0x18)));
            break;
        }
    }
}

int main(int argc, char **argv)
{
    int all = argc > 1 && (argv[1][0] == '/' || argv[1][0] == '-') && (argv[1][1] == 'A' || argv[1][1] == 'a');
    dos64_smbios_info info;

    // The table's length first, then the table itself, into memory of that size.
    int64_t length = dos64_get_smbios(&info, NULL, 0);

    if(length <= 0)
    {
        printf("The machine has no SMBIOS.\n");
        return 1;
    }

    uint8_t *table = malloc((size_t)length + 2);

    if(!table) return 1;

    length = dos64_get_smbios(&info, table, (size_t)length);
    memset(table + length, 0, 2);
    printf("SMBIOS %u.%u, %lld bytes of structures at %llXh\n\n", info.major, info.minor, (long long)length,
           (unsigned long long)info.table_address);

    for(const uint8_t *at = table; at + 4 <= table + length;)
    {
        structure s = {at, at[1], (const char *)at + at[1]};

        if(s.length < 4 || at + s.length > table + length) break;

        if(all) printf("Type %3u, handle %04X, %u bytes\n", at[0], at[2] | at[3] << 8, s.length);

        show(&s);

        if(at[0] == 127) break;

        // The next structure follows the two zeros that end this one's strings.
        const uint8_t *next = at + s.length;

        while(next + 1 < table + length && (next[0] || next[1])) next++;

        at = next + 2;
    }

    free(table);

    return 0;
}