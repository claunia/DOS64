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
 * @file symbols.c
 * @brief mkpkg's debug files (D379): an image's GUID and age, its debug file's path in the symbol tree, and debug
 * packages' manifests.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "symbols.h"

#define DEBUG_DIRECTORY     6  ///< The debug directory's entry in the optional header's data directories.
#define DEBUG_TYPE_CODEVIEW 2

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/** Whether @p count bytes at @p offset are inside @p size. */
static bool inside(size_t size, uint64_t offset, uint64_t count) { return offset <= size && count <= size - offset; }

/** A section's name, the string table's when it is a long one ("/n"). */
static void section_name(const uint8_t *data, size_t size, const uint8_t *header, uint64_t strings, char *out,
                         size_t out_size)
{
    char shortname[9];

    memcpy(shortname, header, 8);
    shortname[8] = '\0';
    snprintf(out, out_size, "%s", shortname);

    if(shortname[0] != '/' || !strings) return;

    char    *end;
    uint64_t at = strings + strtoul(shortname + 1, &end, 10);

    if(*end || end == shortname + 1 || at >= size) return;

    const uint8_t *name = data + at;
    size_t         n    = 0;

    while(at + n < size && name[n]) n++;

    if(at + n < size) snprintf(out, out_size, "%.*s", (int)n, (const char *)name);
}

bool mkpkg_image_read(const uint8_t *data, size_t size, mkpkg_image *image)
{
    memset(image, 0, sizeof(*image));

    if(size < 0x40 || data[0] != 'M' || data[1] != 'Z') return false;

    uint32_t pe = get32(data + 0x3C);

    if(!inside(size, pe, 24) || memcmp(data + pe, "PE\0\0", 4)) return false;

    const uint8_t *coff     = data + pe + 4;
    uint16_t       sections = get16(coff + 2);
    uint32_t       symbols = get32(coff + 8), symbol_count = get32(coff + 12);
    uint16_t       optional = get16(coff + 16);
    uint64_t       at       = pe + 24;

    if(!inside(size, at, optional) || optional < 112 || get16(data + at) != 0x20B) return false;

    const uint8_t *opt         = data + at;
    uint32_t       directories = get32(opt + 108);
    uint64_t       table       = at + optional;

    if(!inside(size, table, (uint64_t)sections * 40)) return false;

    // The string table follows the symbols; the long names of sections are in it.
    uint64_t strings = symbols ? symbols + (uint64_t)symbol_count * 18 : 0;

    if(strings && !inside(size, strings, 4)) strings = 0;

    uint32_t debug_rva = 0, debug_size = 0;

    if(directories > DEBUG_DIRECTORY && optional >= 112 + (DEBUG_DIRECTORY + 1) * 8)
    {
        debug_rva  = get32(opt + 112 + DEBUG_DIRECTORY * 8);
        debug_size = get32(opt + 112 + DEBUG_DIRECTORY * 8 + 4);
    }

    uint64_t debug_offset = 0;
    bool     found        = false;

    for(uint16_t i = 0; i < sections; i++)
    {
        const uint8_t *s = data + table + (uint64_t)i * 40;
        char           name[256];

        section_name(data, size, s, strings, name, sizeof(name));

        if(!strncmp(name, ".debug_", 7)) image->has_debug_sections = true;

        uint32_t virtual_size = get32(s + 8), rva = get32(s + 12), raw_size = get32(s + 16), raw = get32(s + 20);
        uint32_t extent = virtual_size > raw_size ? virtual_size : raw_size;

        if(debug_rva && !found && debug_rva >= rva && debug_rva - rva < extent && debug_rva - rva < raw_size)
        {
            debug_offset = (uint64_t)raw + (debug_rva - rva);
            found        = true;
        }
    }

    if(!found || !inside(size, debug_offset, debug_size)) return true;

    // Each entry is 28 bytes: the CodeView one points at "RSDS", the GUID and the age.
    for(uint32_t i = 0; i + 28 <= debug_size; i += 28)
    {
        const uint8_t *entry = data + debug_offset + i;
        uint32_t       raw   = get32(entry + 24);

        if(get32(entry + 12) != DEBUG_TYPE_CODEVIEW || get32(entry + 16) < 24 || !inside(size, raw, 24)) continue;

        const uint8_t *record = data + raw;

        if(memcmp(record, "RSDS", 4)) continue;

        const uint8_t *g = record + 4;
        int n = snprintf(image->key, sizeof(image->key), "%08X%04X%04X", (unsigned)get32(g), (unsigned)get16(g + 4),
                         (unsigned)get16(g + 6));

        for(int b = 8; b < 16; b++) n += snprintf(image->key + n, sizeof(image->key) - (size_t)n, "%02X", g[b]);

        // The age in hexadecimal without leading zeros; 40 characters hold a GUID and an age of up to 8 digits.
        char age[9];

        snprintf(age, sizeof(age), "%X", (unsigned)get32(record + 20));

        if((size_t)n + strlen(age) >= sizeof(image->key)) return true;

        strcat(image->key, age);
        break;
    }

    return true;
}

bool mkpkg_image_read_file(const char *path, mkpkg_image *image)
{
    FILE *in = fopen(path, "rb");

    memset(image, 0, sizeof(*image));

    if(!in) return false;

    fseek(in, 0, SEEK_END);

    long     size = ftell(in);
    uint8_t *data = size > 0 ? malloc((size_t)size) : NULL;

    fseek(in, 0, SEEK_SET);

    bool ok = data && fread(data, 1, (size_t)size, in) == (size_t)size && mkpkg_image_read(data, (size_t)size, image);

    free(data);
    fclose(in);
    return ok;
}

bool mkpkg_symbol_path(const char *file_name, const char *key, char separator, char *out, size_t size)
{
    const char *dot   = strrchr(file_name, '.');
    size_t      stem  = dot ? (size_t)(dot - file_name) : strlen(file_name);
    bool        lower = false;

    for(const char *p = file_name; *p; p++)
        if(*p >= 'a' && *p <= 'z') lower = true;

    int n = snprintf(out, size, "%s%c%s%c%.*s%s", file_name, separator, key, separator, (int)stem, file_name,
                     lower ? ".dbg" : ".DBG");

    return n >= 0 && (size_t)n < size;
}

bool mkpkg_debug_manifest(const pkg_manifest *package, pkg_manifest *debug)
{
    pkg_manifest_init(debug);

    int n = snprintf(debug->name, sizeof(debug->name), "%s%s", package->name, MKPKG_DEBUG_SUFFIX);

    if(n < 0 || (size_t)n >= sizeof(debug->name) || !pkg_name_valid(debug->name)) return false;

    snprintf(debug->version, sizeof(debug->version), "%s", package->version);
    snprintf(debug->title, sizeof(debug->title), "Debugging information for %.100s",
             package->title[0] ? package->title : package->name);
    snprintf(debug->description, sizeof(debug->description),
             "The debugging information of %.31s's programs, drivers and DLLs, which DEBUG reads", package->name);
    snprintf(debug->group, sizeof(debug->group), "%s", package->group);
    snprintf(debug->licenses, sizeof(debug->licenses), "%s", package->licenses);
    snprintf(debug->repository, sizeof(debug->repository), "%s", package->repository);
    snprintf(debug->commit, sizeof(debug->commit), "%s", package->commit);
    debug->sources      = package->sources;
    debug->source_count = package->source_count;

    // The package it was split from, at exactly its version: another build's debug files would not match.
    debug->depends = calloc(1, sizeof(pkg_dependency));

    if(!debug->depends) return false;

    snprintf(debug->depends[0].name, sizeof(debug->depends[0].name), "%s", package->name);
    snprintf(debug->depends[0].version, sizeof(debug->depends[0].version), "%s", package->version);
    debug->depends[0].relation = PKG_EQUAL;
    debug->depend_count        = 1;
    return true;
}

void mkpkg_debug_manifest_free(pkg_manifest *debug)
{
    free(debug->depends);
    debug->depends      = NULL;
    debug->depend_count = 0;
}