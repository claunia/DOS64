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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file resource_server.cpp
 * @brief Serves a program's compiled resources to the host tests' fake hosts (D344); see resource_server.h.
 *
 * The walk mirrors the .rsrc directory format SRSC writes and lib/sapphire reads: a root directory of
 * named type entries, each pointing to a directory of numbered entries, each pointing to a directory of
 * language entries, whose entries point at data entries holding the section-relative offset and size of
 * an SRES blob. All offsets are relative to the start of the section. Every offset and size read is
 * checked against the section's size; corrupt data is refused, not crashed on.
 */

#include "resource_server.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace
{

std::vector<unsigned char> g_section; ///< The .rsrc section's content.

unsigned get16(const unsigned char *p) { return (unsigned)(p[0] | (p[1] << 8)); }

unsigned get32(const unsigned char *p)
{
    return (unsigned)(p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24));
}

const unsigned DIR_SIZE   = 16;         ///< IMAGE_RESOURCE_DIRECTORY.
const unsigned ENTRY_SIZE = 8;          ///< IMAGE_RESOURCE_DIRECTORY_ENTRY.
const unsigned DATA_SIZE  = 16;         ///< IMAGE_RESOURCE_DATA_ENTRY.
const unsigned FLAG_NAME  = 0x80000000u; ///< The entry's name field is an offset to a Unicode string.
const unsigned FLAG_DIR   = 0x80000000u; ///< The entry's offset field points to a directory, not a data entry.
const unsigned SRES_HEADER = 16;        ///< "SRES", version, type, payload size, reserved.

/** The named type strings, indexed by SAP_RESTYPE_*, as SRSC writes them and lib/sapphire reads them. */
const char *const type_names[] = {nullptr, "SAPPTREE", "SAPPMENU", "SAPPSTR",
                                  "SAPPIMG", nullptr, "SAPPCURS", "SAPPFONT", "SAPPDATA"};

/** The Unicode string at section offset @p off, compared to @p name. */
bool name_equals(unsigned off, const char *name)
{
    if(off + 2 > g_section.size()) return false;

    const unsigned char *p   = g_section.data() + off;
    unsigned            len = get16(p);
    size_t              n   = std::strlen(name);

    if(len != n || off + 2 + len * 2 > g_section.size()) return false;

    for(unsigned i = 0; i < len; i++)
        if(get16(p + 2 + i * 2) != (unsigned char)name[i]) return false;

    return true;
}

/** The entry of the directory at section offset @p dir_off matching @p name (named entries) or @p id (ID
 *  entries). Returns the entry's raw offset field, or -1 when there is none. */
long find_entry(unsigned dir_off, const char *name, unsigned id)
{
    if(dir_off + DIR_SIZE > g_section.size()) return -1;

    const unsigned char *dir   = g_section.data() + dir_off;
    unsigned            named = get16(dir + 12);
    unsigned            ids   = get16(dir + 14);
    unsigned            total = named + ids;

    if(dir_off + DIR_SIZE + (size_t)total * ENTRY_SIZE > g_section.size()) return -1;

    for(unsigned i = 0; i < total; i++)
    {
        const unsigned char *e         = dir + DIR_SIZE + (size_t)i * ENTRY_SIZE;
        unsigned            name_or_id = get32(e);

        if(name)
        {
            if(!(name_or_id & FLAG_NAME)) continue;
            if(!name_equals(name_or_id & 0x7FFFFFFFu, name)) continue;
        }
        else
        {
            if(name_or_id & FLAG_NAME) continue;
            if((name_or_id & 0xFFFFu) != id) continue;
        }

        return (long)get32(e + 4);
    }

    return -1;
}

/** The SRES blob of the resource of @p type and @p number: walks type, number and language, and validates
 *  the blob's header. Returns the payload's offset within the section and sets @p payload_size, or false. */
bool find_payload(int type, int number, unsigned *payload_off, unsigned *payload_size)
{
    if(type <= 0 || type > 8 || !type_names[type] || number < 1) return false;

    /* Level 1: the type, by its named string, in the root directory at section offset 0. */
    long type_dir = find_entry(0, type_names[type], 0);
    if(type_dir < 0 || !(type_dir & FLAG_DIR)) return false;

    /* Level 2: the resource's number in the type's directory. */
    long name_dir = find_entry((unsigned)type_dir & 0x7FFFFFFFu, nullptr, (unsigned)number);
    if(name_dir < 0 || !(name_dir & FLAG_DIR)) return false;

    /* Level 3: the language. Prefer US English (0x0409), else the first ID entry, as lib/sapphire's
     * reader chooses. */
    unsigned dir_off = (unsigned)name_dir & 0x7FFFFFFFu;

    if(dir_off + DIR_SIZE > g_section.size()) return false;

    const unsigned char *dir   = g_section.data() + dir_off;
    unsigned            named = get16(dir + 12);
    unsigned            ids   = get16(dir + 14);

    if(!ids || dir_off + DIR_SIZE + (size_t)(named + ids) * ENTRY_SIZE > g_section.size()) return false;

    unsigned lang = get32(dir + DIR_SIZE + (size_t)named * ENTRY_SIZE) & 0xFFFFu; /* the first ID entry */

    for(unsigned i = 0; i < ids; i++)
    {
        unsigned id = get32(dir + DIR_SIZE + (size_t)(named + i) * ENTRY_SIZE) & 0xFFFFu;

        if(id == 0x0409u)
        {
            lang = id;
            break;
        }
    }

    long data_entry = find_entry(dir_off, nullptr, lang);
    if(data_entry < 0 || (data_entry & FLAG_DIR)) return false;

    /* The data entry: the section-relative offset and size of the SRES blob. */
    unsigned de_off = (unsigned)data_entry;

    if(de_off + DATA_SIZE > g_section.size()) return false;

    const unsigned char *de       = g_section.data() + de_off;
    unsigned            blob_off = get32(de);
    unsigned            blob_size = get32(de + 4);

    if(blob_off + SRES_HEADER > g_section.size() || blob_size < SRES_HEADER ||
       blob_off + blob_size > g_section.size())
        return false;

    /* The SRES header: signature, version, type and payload size. */
    const unsigned char *blob = g_section.data() + blob_off;

    if(get32(blob) != 0x53455253u || get16(blob + 4) != 1 || get16(blob + 6) != (unsigned)type)
        return false;

    unsigned size = get32(blob + 8);

    if(size > blob_size - SRES_HEADER) return false;

    *payload_off  = blob_off + SRES_HEADER;
    *payload_size = size;
    return true;
}

} // namespace

bool test_resources_open(const char *rsrc_section_path)
{
    FILE *f = std::fopen(rsrc_section_path, "rb");

    if(!f) return false;

    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);

    if(size <= 0)
    {
        std::fclose(f);
        return false;
    }

    g_section.resize((size_t)size);

    bool ok = std::fread(g_section.data(), 1, (size_t)size, f) == (size_t)size;
    std::fclose(f);

    if(!ok) g_section.clear();

    return ok;
}

const void *test_resource_data(int type, int number, size_t *size)
{
    if(size) *size = 0;

    unsigned off, payload_size;

    if(!find_payload(type, number, &off, &payload_size)) return nullptr;

    if(size) *size = payload_size;

    return g_section.data() + off;
}

const char *test_resource_string(int table_id, int string_id)
{
    unsigned off, payload_size;

    if(!find_payload(3 /* SAP_RESTYPE_STRING */, table_id, &off, &payload_size)) return nullptr;

    const unsigned char *data = g_section.data() + off;

    if(payload_size < 4) return nullptr;

    unsigned count = get32(data);

    if(4 + (size_t)count * 8 > payload_size) return nullptr;

    /* The entries are sorted by id, as SRSC writes them: binary search. */
    unsigned lo = 0, hi = count;

    while(lo < hi)
    {
        unsigned            mid = lo + (hi - lo) / 2;
        const unsigned char *e   = data + 4 + (size_t)mid * 8;
        unsigned            id  = get32(e);

        if(id == (unsigned)string_id)
        {
            unsigned text_off = get32(e + 4);

            if(text_off >= payload_size) return nullptr;

            const char *s = (const char *)(data + text_off);

            if(!memchr(s, 0, payload_size - text_off)) return nullptr;

            return s;
        }

        if(id < (unsigned)string_id)
            lo = mid + 1;
        else
            hi = mid;
    }

    return nullptr;
}
