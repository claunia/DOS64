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
 * @file pefile.c
 * @brief PE32+ files as DEBUG reads them for their debugging information: sections, long names, the debug directory
 * and the exports.
 */

#include "pefile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MACHINE_AMD64       0x8664
#define PE32_PLUS           0x20B
#define FILE_DLL            0x2000
#define SECTION_HEADER_SIZE 40
#define SYMBOL_SIZE         18
#define DIRECTORY_EXPORT    0
#define DIRECTORY_DEBUG     6
#define DEBUG_ENTRY_SIZE    28
#define DEBUG_TYPE_CODEVIEW 2
#define EXPORT_HEADER_SIZE  40

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p + 4) << 32; }

static bool fits(uint64_t offset, uint64_t length, size_t size) { return offset <= size && length <= size - offset; }

/** A NUL-terminated string at @p p, of which @p available bytes are in the file; NULL when it does not end there. */
static const char *string_at(const uint8_t *p, size_t available)
{
    if(!p || !memchr(p, 0, available)) return NULL;

    return (const char *)p;
}

/** The value of a //name: six base64 digits, the offset of a name beyond what /n's seven decimal digits reach. */
static bool base64_offset(const char *digits, uint32_t *offset)
{
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint64_t          value      = 0;

    for(int i = 0; i < 6 && digits[i]; i++)
    {
        const char *at = strchr(alphabet, digits[i]);

        if(!at || !*at) return false;
        value = value * 64 + (uint64_t)(at - alphabet);
    }

    if(value > UINT32_MAX) return false;
    *offset = (uint32_t)value;

    return true;
}

static void section_name(const uint8_t *header, const uint8_t *strings, uint32_t strings_size, char *out)
{
    char short_name[9];

    memcpy(short_name, header, 8);
    short_name[8] = 0;

    uint32_t offset = 0;
    bool     long_name;

    if(short_name[0] == '/' && short_name[1] == '/')
        long_name = base64_offset(short_name + 2, &offset);
    else if(short_name[0] == '/' && short_name[1] >= '0' && short_name[1] <= '9')
    {
        long_name = true;

        for(const char *d = short_name + 1; *d; d++)
        {
            if(*d < '0' || *d > '9')
            {
                long_name = false;
                break;
            }

            offset = offset * 10 + (uint32_t)(*d - '0');
        }
    }
    else
        long_name = false;

    // The string table's first four bytes are its size, so no name starts before them.
    if(long_name && strings && offset >= 4 && offset < strings_size)
    {
        const char *name = string_at(strings + offset, strings_size - offset);

        if(name)
        {
            strncpy(out, name, PEFILE_NAME_MAX - 1);
            out[PEFILE_NAME_MAX - 1] = 0;
            return;
        }
    }

    memcpy(out, short_name, 9);
}

const uint8_t *pefile_at_rva(const pefile *pe, uint32_t rva, size_t *available)
{
    for(uint16_t i = 0; i < pe->section_count; i++)
    {
        const pefile_section *s    = &pe->sections[i];
        uint32_t              span = s->virtual_size ? s->virtual_size : s->raw_size;

        if(rva < s->virtual_address || rva - s->virtual_address >= span) continue;

        uint32_t into = rva - s->virtual_address;
        uint32_t used = s->raw_size < span ? s->raw_size : span;

        if(into >= used || !fits(s->raw_offset, used, pe->size)) return NULL;
        if(available) *available = used - into;

        return pe->data + s->raw_offset + into;
    }

    return NULL;
}

static void read_codeview(pefile *pe, uint32_t rva, uint32_t size)
{
    size_t         available;
    const uint8_t *entries = pefile_at_rva(pe, rva, &available);

    if(!entries || available < size) return;

    for(uint32_t at = 0; at + DEBUG_ENTRY_SIZE <= size; at += DEBUG_ENTRY_SIZE)
    {
        const uint8_t *entry  = entries + at;
        uint32_t       length = get32(entry + 16);
        uint32_t       offset = get32(entry + 24);

        if(get32(entry + 12) != DEBUG_TYPE_CODEVIEW || length < 24 || !fits(offset, length, pe->size)) continue;

        const uint8_t *record = pe->data + offset;

        if(memcmp(record, "RSDS", 4)) continue;

        memcpy(pe->guid, record + 4, 16);
        pe->age          = get32(record + 20);
        pe->pdb_name     = string_at(record + 24, length - 24);
        pe->has_codeview = true;

        if(!pe->pdb_name) pe->pdb_name = "";

        return;
    }
}

static int compare_exports(const void *a, const void *b)
{
    const pefile_export *x = a, *y = b;

    if(x->rva != y->rva) return x->rva < y->rva ? -1 : 1;

    return x->ordinal < y->ordinal ? -1 : x->ordinal > y->ordinal;
}

static pefile_status read_exports(pefile *pe, uint32_t rva, uint32_t size)
{
    size_t         available;
    const uint8_t *header = pefile_at_rva(pe, rva, &available);

    if(!header || available < EXPORT_HEADER_SIZE) return PEFILE_OK;

    size_t         name_room;
    const uint8_t *name     = pefile_at_rva(pe, get32(header + 12), &name_room);
    uint32_t       base     = get32(header + 16);
    uint32_t       count    = get32(header + 20);
    uint32_t       names    = get32(header + 24);
    size_t         room[3]  = {0, 0, 0};
    const uint8_t *function = pefile_at_rva(pe, get32(header + 28), &room[0]);
    const uint8_t *pointer  = pefile_at_rva(pe, get32(header + 32), &room[1]);
    const uint8_t *ordinal  = pefile_at_rva(pe, get32(header + 36), &room[2]);

    pe->dll_name = name ? string_at(name, name_room) : NULL;

    if(!function || count > room[0] / 4) return PEFILE_OK;
    if(!pointer || !ordinal || names > room[1] / 4 || names > room[2] / 2) names = 0;
    if(!count) return PEFILE_OK;

    pe->exports = calloc(count, sizeof(*pe->exports));

    if(!pe->exports) return PEFILE_NO_MEMORY;

    for(uint32_t i = 0; i < count; i++)
    {
        pefile_export *e      = &pe->exports[pe->export_count];
        uint32_t       target = get32(function + 4 * i);

        if(!target) continue;

        e->ordinal = base + i;

        if(target >= rva && target - rva < size)
        {
            size_t at_room;

            e->forward = string_at(pefile_at_rva(pe, target, &at_room), at_room);
        }
        else
            e->rva = target;

        for(uint32_t n = 0; n < names; n++)
        {
            if(get16(ordinal + 2 * n) != i) continue;

            size_t at_room;

            e->name = string_at(pefile_at_rva(pe, get32(pointer + 4 * n), &at_room), at_room);
            break;
        }

        pe->export_count++;
    }

    qsort(pe->exports, pe->export_count, sizeof(*pe->exports), compare_exports);

    return PEFILE_OK;
}

pefile_status pefile_parse(pefile *pe, const void *data, size_t size)
{
    const uint8_t *f = data;

    memset(pe, 0, sizeof(*pe));
    pe->data     = f;
    pe->size     = size;
    pe->pdb_name = "";

    if(size < 64 || f[0] != 'M' || f[1] != 'Z') return size < 64 ? PEFILE_TRUNCATED : PEFILE_NOT_PE;

    uint32_t signature = get32(f + 0x3C);

    if(!fits(signature, 4 + 20, size)) return PEFILE_TRUNCATED;
    if(memcmp(f + signature, "PE\0\0", 4)) return PEFILE_NOT_PE;

    const uint8_t *coff          = f + signature + 4;
    uint16_t       optional_size = get16(coff + 16);
    uint32_t       optional      = signature + 4 + 20;

    if(get16(coff) != MACHINE_AMD64) return PEFILE_NOT_PE;
    if(!fits(optional, optional_size, size) || optional_size < 112) return PEFILE_TRUNCATED;

    const uint8_t *o = f + optional;

    if(get16(o) != PE32_PLUS) return PEFILE_NOT_PE;

    pe->entry      = get32(o + 16);
    pe->image_base = get64(o + 24);
    pe->image_size = get32(o + 56);
    pe->dll        = get16(coff + 18) & FILE_DLL;

    uint32_t directories = get32(o + 108);

    if(directories > (optional_size - 112u) / 8) directories = (optional_size - 112u) / 8;

    // The string table follows the symbols, its size first.
    uint32_t       symbols      = get32(coff + 8);
    uint64_t       strings_at   = symbols + (uint64_t)get32(coff + 12) * SYMBOL_SIZE;
    const uint8_t *strings      = NULL;
    uint32_t       strings_size = 0;

    if(symbols && fits(strings_at, 4, size))
    {
        strings_size = get32(f + strings_at);

        if(fits(strings_at, strings_size, size))
            strings = f + strings_at;
        else
            strings_size = 0;
    }

    uint16_t count = get16(coff + 2);
    uint32_t table = optional + optional_size;

    if(!fits(table, (uint64_t)count * SECTION_HEADER_SIZE, size)) return PEFILE_TRUNCATED;

    pe->sections = calloc(count ? count : 1, sizeof(*pe->sections));

    if(!pe->sections) return PEFILE_NO_MEMORY;

    for(uint16_t i = 0; i < count; i++)
    {
        const uint8_t  *h = f + table + (uint32_t)i * SECTION_HEADER_SIZE;
        pefile_section *s = &pe->sections[i];

        section_name(h, strings, strings_size, s->name);
        s->virtual_size    = get32(h + 8);
        s->virtual_address = get32(h + 12);
        s->raw_size        = get32(h + 16);
        s->raw_offset      = get32(h + 20);
        s->characteristics = get32(h + 36);

        // A section reaching past the end of the file has no bytes there to read.
        if(!fits(s->raw_offset, s->raw_size, size)) s->raw_size = 0;
    }

    pe->section_count = count;

    if(directories > DIRECTORY_DEBUG)
        read_codeview(pe, get32(o + 112 + 8 * DIRECTORY_DEBUG), get32(o + 116 + 8 * DIRECTORY_DEBUG));

    if(directories > DIRECTORY_EXPORT)
        return read_exports(pe, get32(o + 112 + 8 * DIRECTORY_EXPORT), get32(o + 116 + 8 * DIRECTORY_EXPORT));

    return PEFILE_OK;
}

void pefile_free(pefile *pe)
{
    free(pe->sections);
    free(pe->exports);
    pe->sections      = NULL;
    pe->exports       = NULL;
    pe->section_count = 0;
    pe->export_count  = 0;
}

const pefile_section *pefile_find(const pefile *pe, const char *name)
{
    for(uint16_t i = 0; i < pe->section_count; i++)
        if(!strcmp(pe->sections[i].name, name)) return &pe->sections[i];

    // The linker cuts the names of sections that are not for debugging to eight characters.
    if(strlen(name) > 8)
        for(uint16_t i = 0; i < pe->section_count; i++)
            if(strlen(pe->sections[i].name) == 8 && !strncmp(pe->sections[i].name, name, 8)) return &pe->sections[i];

    return NULL;
}

bool pefile_section_bytes(const pefile *pe, const char *name, const uint8_t **bytes, size_t *size)
{
    const pefile_section *s = pefile_find(pe, name);

    if(!s || !s->raw_size) return false;

    // The raw size is rounded up to the file's alignment; the virtual size is what the section holds.
    uint32_t used = s->virtual_size && s->virtual_size < s->raw_size ? s->virtual_size : s->raw_size;

    *bytes = pe->data + s->raw_offset;
    *size  = used;

    return true;
}

bool pefile_symbol_key(const pefile *pe, char *out, size_t size)
{
    if(!pe->has_codeview || size < 41) return false;

    const uint8_t *g = pe->guid;
    int n = snprintf(out, size, "%08X%04X%04X", (unsigned)get32(g), (unsigned)get16(g + 4), (unsigned)get16(g + 6));

    for(int i = 8; i < 16; i++) n += snprintf(out + n, size - (size_t)n, "%02X", g[i]);

    snprintf(out + n, size - (size_t)n, "%X", (unsigned)pe->age);

    return true;
}

const pefile_export *pefile_export_at(const pefile *pe, uint32_t rva)
{
    const pefile_export *best = NULL;

    for(size_t i = 0; i < pe->export_count; i++)
    {
        if(pe->exports[i].forward || pe->exports[i].rva > rva) continue;
        best = &pe->exports[i];
    }

    return best;
}