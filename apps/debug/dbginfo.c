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
 * @file dbginfo.c
 * @brief The debugging information of one image as DEBUG holds it: loading it from a PE32+ file, and its queries.
 */

#include "dbginfo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STRING_BLOCK_SIZE 4096

struct dbg_string_block
{
    dbg_string_block *next;
    size_t            used;
    size_t            size;
    char              text[];
};

const char *dbg_info_keep(dbg_info *info, const char *text, size_t length)
{
    if(length == SIZE_MAX) length = strlen(text);

    dbg_string_block *block = info->strings;

    if(!block || block->size - block->used < length + 1)
    {
        size_t size = length + 1 > STRING_BLOCK_SIZE ? length + 1 : STRING_BLOCK_SIZE;

        block = malloc(sizeof(*block) + size);

        if(!block) return NULL;

        block->next   = info->strings;
        block->used   = 0;
        block->size   = size;
        info->strings = block;
    }

    char *kept = block->text + block->used;

    memcpy(kept, text, length);
    kept[length] = 0;
    block->used += length + 1;

    return kept;
}

/** Makes room for one more element of @p size bytes in the array at @p array holding @p count. */
static bool grow(void **array, size_t count, size_t size)
{
    // Powers of two: room is made when the count reaches one.
    if(count && (count & (count - 1))) return true;

    void *bigger = realloc(*array, (count ? count * 2 : 16) * size);

    if(!bigger) return false;

    *array = bigger;

    return true;
}

uint32_t dbg_info_add_range(dbg_info *info, uint64_t low, uint64_t high)
{
    if(!grow((void **)&info->ranges, info->range_count, sizeof(*info->ranges))) return DBG_NONE;

    info->ranges[info->range_count] = (dbg_range){low, high};

    return (uint32_t)info->range_count++;
}

static int compare_symbols(const void *a, const void *b)
{
    const dbg_symbol *x = a, *y = b;

    if(x->address != y->address) return x->address < y->address ? -1 : 1;

    return x->kind < y->kind ? -1 : x->kind > y->kind;
}

void dbg_info_add_exports(dbg_info *info, const pefile *image)
{
    for(size_t i = 0; i < image->export_count; i++)
    {
        const pefile_export *e = &image->exports[i];

        if(e->forward) continue;
        if(!grow((void **)&info->symbols, info->symbol_count, sizeof(*info->symbols))) return;

        // A copy: the image may be another file than the model's, freed before it.
        char        ordinal[16];
        const char *name;

        if(e->name)
            name = dbg_info_keep(info, e->name, SIZE_MAX);
        else
        {
            snprintf(ordinal, sizeof(ordinal), "#%u", (unsigned)e->ordinal);
            name = dbg_info_keep(info, ordinal, SIZE_MAX);
        }

        if(!name) return;

        info->symbols[info->symbol_count++] = (dbg_symbol){
            .name = name, .address = image->image_base + e->rva, .kind = DBG_SYMBOL_EXPORT, .ordinal = e->ordinal};
    }

    if(info->symbol_count) qsort(info->symbols, info->symbol_count, sizeof(*info->symbols), compare_symbols);

    // An export's size reaches the next symbol's address.
    for(size_t i = 0; i < info->symbol_count; i++)
    {
        dbg_symbol *e = &info->symbols[i];

        if(e->kind != DBG_SYMBOL_EXPORT || e->size) continue;

        for(size_t next = i + 1; next < info->symbol_count; next++)
            if(info->symbols[next].address > e->address)
            {
                e->size = info->symbols[next].address - e->address;
                break;
            }
    }
}

static void read_units(dbg_info *info)
{
    info->units = calloc(info->dw.unit_count ? info->dw.unit_count : 1, sizeof(*info->units));

    if(!info->units) return;

    for(size_t i = 0; i < info->dw.unit_count; i++)
    {
        dw_unit  *u = &info->dw.units[i];
        dbg_unit *m = &info->units[i];
        dw_die    die;
        dw_range  ranges[64];

        m->name        = u->name;
        m->comp_dir    = u->comp_dir;
        m->producer    = u->producer;
        m->language    = u->language;
        m->die         = u->die_offset;
        m->first_range = (uint32_t)info->range_count;
        m->first_file  = (uint32_t)info->file_map_count;

        if(dwarf_unit_die(&info->dw, u, &die))
        {
            size_t count = dwarf_ranges(&info->dw, &die, ranges, 64);

            for(size_t r = 0; r < count && r < 64; r++)
                if(dbg_info_add_range(info, ranges[r].low, ranges[r].high) != DBG_NONE) m->range_count++;
        }
    }

    info->unit_count = info->dw.unit_count;
}

bool dbg_info_load(dbg_info *info, const void *data, size_t size)
{
    memset(info, 0, sizeof(*info));

    if(pefile_parse(&info->pe, data, size) != PEFILE_OK)
    {
        pefile_free(&info->pe);
        return false;
    }

    info->image_base = info->pe.image_base;

    dw_section sections[DW_SECTION_COUNT];

    memset(sections, 0, sizeof(sections));

    for(int id = 0; id < DW_SECTION_COUNT; id++)
    {
        const pefile_section *s = pefile_find(&info->pe, dw_section_name((dw_section_id)id));

        if(s && pefile_section_bytes(&info->pe, s->name, &sections[id].data, &sections[id].size))
            sections[id].address = info->pe.image_base + s->virtual_address;
    }

    info->has_dwarf = sections[DW_SECTION_INFO].data && dwarf_open(&info->dw, sections);

    if(info->has_dwarf)
    {
        read_units(info);
        dbg_dwarf_lines(info);
        dbg_dwarf_symbols(info);
        dbg_dwarf_types(info);
        // LINES
        // SYMBOLS
    }
    else
        memcpy(info->dw.sections, sections, sizeof(sections));

    dbg_info_add_exports(info, &info->pe);

    return true;
}

bool dbg_info_load_file(dbg_info *info, const char *path)
{
    FILE *f = fopen(path, "rb");

    memset(info, 0, sizeof(*info));

    if(!f) return false;

    uint8_t *data = NULL;
    size_t   size = 0, room = 0;

    for(;;)
    {
        if(size == room)
        {
            room            = room ? room * 2 : 65536;
            uint8_t *bigger = realloc(data, room);

            if(!bigger)
            {
                free(data);
                fclose(f);
                return false;
            }

            data = bigger;
        }

        size_t got = fread(data + size, 1, room - size, f);

        size += got;

        if(!got) break;
    }

    fclose(f);

    if(!dbg_info_load(info, data, size))
    {
        free(data);
        return false;
    }

    info->owned = data;

    return true;
}

void dbg_info_free(dbg_info *info)
{
    while(info->strings)
    {
        dbg_string_block *next = info->strings->next;

        free(info->strings);
        info->strings = next;
    }

    // A PDB's units stand as DWARF's too, for their location lists.
    if(info->has_dwarf || info->has_pdb) dwarf_close(&info->dw);

    pefile_free(&info->pe);
    free(info->units);
    free(info->files);
    free(info->file_map);
    free(info->rows);
    free(info->ranges);
    free(info->functions);
    free(info->scopes);
    free(info->variables);
    free(info->symbols);
    free(info->types);
    free(info->members);
    free(info->type_dies);
    free(info->type_order);
    free(info->owned);
    memset(info, 0, sizeof(*info));
}

uint32_t dbg_unit_file(const dbg_info *info, uint32_t unit, uint64_t number)
{
    if(unit >= info->unit_count || number >= info->units[unit].file_count) return DBG_NONE;

    return info->file_map[info->units[unit].first_file + number];
}

const dbg_symbol *dbg_symbol_at(const dbg_info *info, uint64_t address)
{
    const dbg_symbol *best = NULL;
    size_t            low = 0, high = info->symbol_count;

    // The last symbol at or before the address.
    while(low < high)
    {
        size_t mid = (low + high) / 2;

        if(info->symbols[mid].address <= address)
            low = mid + 1;
        else
            high = mid;
    }

    if(low) best = &info->symbols[low - 1];

    if(best && best->size && address - best->address >= best->size) return NULL;

    return best;
}