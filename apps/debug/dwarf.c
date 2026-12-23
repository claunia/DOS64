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
 * @file dwarf.c
 * @brief DWARF 4 and 5 for DEBUG: the reading primitives, compilation units, abbreviations, attribute forms, strings,
 * address and range tables, and the walk of a unit's tree of entries.
 */

#include "dwarf.h"

#include <stdlib.h>
#include <string.h>

// ----- Reading

void dw_cursor_init(dw_cursor *c, const uint8_t *data, size_t size, uint64_t offset)
{
    c->start = data;
    c->end   = data + size;
    c->error = !data || offset > size;
    c->p     = c->error ? c->end : data + offset;
}

uint64_t dw_tell(const dw_cursor *c) { return (uint64_t)(c->p - c->start); }

size_t dw_left(const dw_cursor *c) { return (size_t)(c->end - c->p); }

static bool take(dw_cursor *c, uint64_t bytes)
{
    if(c->error || bytes > dw_left(c))
    {
        c->error = true;
        c->p     = c->end;
        return false;
    }

    return true;
}

uint64_t dw_uint(dw_cursor *c, unsigned bytes)
{
    uint64_t value = 0;

    if(bytes > 8 || !take(c, bytes)) return 0;

    for(unsigned i = 0; i < bytes; i++) value |= (uint64_t)c->p[i] << (8 * i);

    c->p += bytes;

    return value;
}

uint8_t dw_u8(dw_cursor *c) { return (uint8_t)dw_uint(c, 1); }

uint16_t dw_u16(dw_cursor *c) { return (uint16_t)dw_uint(c, 2); }

uint32_t dw_u32(dw_cursor *c) { return (uint32_t)dw_uint(c, 4); }

uint64_t dw_u64(dw_cursor *c) { return dw_uint(c, 8); }

uint64_t dw_uleb(dw_cursor *c)
{
    uint64_t value = 0;
    unsigned shift = 0;

    for(;;)
    {
        if(!take(c, 1)) return 0;

        uint8_t byte = *c->p++;

        if(shift < 64) value |= (uint64_t)(byte & 0x7F) << shift;

        shift += 7;

        if(!(byte & 0x80)) return value;
    }
}

int64_t dw_sleb(dw_cursor *c)
{
    uint64_t value = 0;
    unsigned shift = 0;
    uint8_t  byte;

    do
    {
        if(!take(c, 1)) return 0;

        byte = *c->p++;

        if(shift < 64) value |= (uint64_t)(byte & 0x7F) << shift;

        shift += 7;
    } while(byte & 0x80);

    if(shift < 64 && (byte & 0x40)) value |= ~(uint64_t)0 << shift;

    return (int64_t)value;
}

uint64_t dw_offset(dw_cursor *c, bool is64) { return dw_uint(c, is64 ? 8 : 4); }

const char *dw_cstr(dw_cursor *c)
{
    const uint8_t *nul = c->error ? NULL : memchr(c->p, 0, dw_left(c));

    if(!nul)
    {
        c->error = true;
        c->p     = c->end;
        return "";
    }

    const char *s = (const char *)c->p;

    c->p = nul + 1;

    return s;
}

void dw_skip(dw_cursor *c, uint64_t bytes)
{
    if(take(c, bytes)) c->p += bytes;
}

uint64_t dw_initial_length(dw_cursor *c, bool *is64)
{
    uint64_t length = dw_u32(c);

    *is64 = false;

    if(length == 0xFFFFFFFF)
    {
        *is64  = true;
        length = dw_u64(c);
    }
    else if(length >= 0xFFFFFFF0)
        c->error = true;

    if(length > dw_left(c)) c->error = true;

    return c->error ? 0 : length;
}

// ----- Sections

const char *dw_section_name(dw_section_id id)
{
    static const char *const names[DW_SECTION_COUNT] = {
        ".debug_info", ".debug_abbrev",   ".debug_str",    ".debug_line_str", ".debug_str_offsets",
        ".debug_addr", ".debug_rnglists", ".debug_ranges", ".debug_line",     ".debug_loclists",
        ".debug_loc",  ".debug_frame",    ".eh_frame",
    };

    return (unsigned)id < DW_SECTION_COUNT ? names[id] : "";
}

static const dw_section *section(const dwarf *dw, dw_section_id id) { return &dw->sections[id]; }

static void cursor_at(dw_cursor *c, const dwarf *dw, dw_section_id id, uint64_t offset)
{ dw_cursor_init(c, section(dw, id)->data, section(dw, id)->size, offset); }

// ----- Abbreviations

static dw_abbrevs *read_abbrevs(dwarf *dw, uint64_t offset)
{
    for(size_t i = 0; i < dw->table_count; i++)
        if(dw->tables[i]->offset == offset) return dw->tables[i];

    dw_abbrevs table = {.offset = offset, .sequential = true};
    size_t     room = 0, spec_room = 0;
    dw_cursor  c;

    cursor_at(&c, dw, DW_SECTION_ABBREV, offset);

    for(;;)
    {
        uint64_t code = dw_uleb(&c);

        if(!code || c.error) break;

        if(table.count == room)
        {
            room            = room ? room * 2 : 32;
            dw_abbrev *list = realloc(table.list, room * sizeof(*list));

            if(!list) goto fail;
            table.list = list;
        }

        dw_abbrev *a = &table.list[table.count];

        a->code     = code;
        a->tag      = (uint16_t)dw_uleb(&c);
        a->children = dw_u8(&c) != 0;
        a->first    = (uint32_t)table.spec_count;
        a->count    = 0;

        for(;;)
        {
            uint64_t name = dw_uleb(&c), form = dw_uleb(&c);
            int64_t  implicit = form == DW_FORM_implicit_const ? dw_sleb(&c) : 0;

            if((!name && !form) || c.error) break;

            if(table.spec_count == spec_room)
            {
                spec_room           = spec_room ? spec_room * 2 : 128;
                dw_attr_spec *specs = realloc(table.specs, spec_room * sizeof(*specs));

                if(!specs) goto fail;
                table.specs = specs;
            }

            table.specs[table.spec_count++] = (dw_attr_spec){(uint16_t)name, (uint16_t)form, implicit};
            a->count++;
        }

        if(code != table.count + 1) table.sequential = false;

        table.count++;
    }

    // Each table is allocated on its own, so that the units' pointers to them stay valid as more are read.
    dw_abbrevs **tables = realloc(dw->tables, (dw->table_count + 1) * sizeof(*tables));

    if(!tables) goto fail;

    dw->tables = tables;

    dw_abbrevs *kept = malloc(sizeof(*kept));

    if(!kept) goto fail;

    *kept                         = table;
    dw->tables[dw->table_count++] = kept;

    return kept;

fail:
    free(table.list);
    free(table.specs);

    return NULL;
}

static const dw_abbrev *find_abbrev(const dw_abbrevs *table, uint64_t code)
{
    if(table->sequential) return code && code <= table->count ? &table->list[code - 1] : NULL;

    for(size_t i = 0; i < table->count; i++)
        if(table->list[i].code == code) return &table->list[i];

    return NULL;
}

// ----- Forms

bool dwarf_address(const dwarf *dw, const dw_unit *unit, uint64_t index, uint64_t *address)
{
    dw_cursor c;

    cursor_at(&c, dw, DW_SECTION_ADDR, unit->addr_base + index * unit->address_size);
    *address = dw_uint(&c, unit->address_size);

    return !c.error;
}

static const char *string_at(const dwarf *dw, dw_section_id id, uint64_t offset)
{
    dw_cursor c;

    cursor_at(&c, dw, id, offset);

    const char *s = dw_cstr(&c);

    return c.error ? NULL : s;
}

const char *dwarf_string_index(const dwarf *dw, const dw_unit *unit, uint64_t index)
{
    dw_cursor c;
    unsigned  size = unit->is64 ? 8 : 4;

    cursor_at(&c, dw, DW_SECTION_STR_OFFSETS, unit->str_offsets_base + index * size);

    uint64_t offset = dw_uint(&c, size);

    return c.error ? NULL : string_at(dw, DW_SECTION_STR, offset);
}

/** The offset of entry @p index of a list table at @p base, which its entries count from. */
static bool list_index(const dwarf *dw, const dw_unit *unit, dw_section_id id, uint64_t base, uint64_t index,
                       uint64_t *offset)
{
    dw_cursor c;
    unsigned  size = unit->is64 ? 8 : 4;

    cursor_at(&c, dw, id, base + index * size);
    *offset = base + dw_uint(&c, size);

    return !c.error;
}

static bool read_form(const dwarf *dw, const dw_unit *unit, dw_cursor *c, uint16_t form, int64_t implicit, dw_value *v)
{
    v->form  = form;
    v->cls   = DW_CLASS_NONE;
    v->u     = 0;
    v->s     = 0;
    v->str   = NULL;
    v->block = NULL;
    v->size  = 0;

    uint64_t index = 0;

    switch(form)
    {
        case DW_FORM_addr:
            v->cls = DW_CLASS_ADDRESS;
            v->u   = dw_uint(c, unit->address_size);
            break;
        case DW_FORM_addrx:
        case DW_FORM_addrx1:
        case DW_FORM_addrx2:
        case DW_FORM_addrx3:
        case DW_FORM_addrx4:
            index  = form == DW_FORM_addrx ? dw_uleb(c) : dw_uint(c, (unsigned)(form - DW_FORM_addrx1 + 1));
            v->cls = DW_CLASS_ADDRESS;
            if(!c->error && !dwarf_address(dw, unit, index, &v->u)) v->cls = DW_CLASS_NONE;
            break;
        case DW_FORM_data1:
        case DW_FORM_data2:
        case DW_FORM_data4:
        case DW_FORM_data8:
            v->cls = DW_CLASS_CONSTANT;
            v->u   = dw_uint(c, form == DW_FORM_data1 ? 1 : form == DW_FORM_data2 ? 2 : form == DW_FORM_data4 ? 4 : 8);
            v->s   = (int64_t)v->u;
            break;
        case DW_FORM_udata:
            v->cls = DW_CLASS_CONSTANT;
            v->u   = dw_uleb(c);
            v->s   = (int64_t)v->u;
            break;
        case DW_FORM_sdata:
            v->cls = DW_CLASS_SIGNED;
            v->s   = dw_sleb(c);
            v->u   = (uint64_t)v->s;
            break;
        case DW_FORM_implicit_const:
            v->cls = DW_CLASS_SIGNED;
            v->s   = implicit;
            v->u   = (uint64_t)implicit;
            break;
        case DW_FORM_data16:
            v->cls   = DW_CLASS_BLOCK;
            v->block = c->p;
            v->size  = 16;
            dw_skip(c, 16);
            break;
        case DW_FORM_string:
            v->cls = DW_CLASS_STRING;
            v->str = dw_cstr(c);
            break;
        case DW_FORM_strp:
        case DW_FORM_line_strp:
            v->cls = DW_CLASS_STRING;
            v->str =
                string_at(dw, form == DW_FORM_strp ? DW_SECTION_STR : DW_SECTION_LINE_STR, dw_offset(c, unit->is64));
            break;
        case DW_FORM_strp_sup:
            dw_offset(c, unit->is64);
            break;
        case DW_FORM_strx:
        case DW_FORM_strx1:
        case DW_FORM_strx2:
        case DW_FORM_strx3:
        case DW_FORM_strx4:
            index  = form == DW_FORM_strx ? dw_uleb(c) : dw_uint(c, (unsigned)(form - DW_FORM_strx1 + 1));
            v->cls = DW_CLASS_STRING;
            v->str = c->error ? NULL : dwarf_string_index(dw, unit, index);
            break;
        case DW_FORM_ref1:
        case DW_FORM_ref2:
        case DW_FORM_ref4:
        case DW_FORM_ref8:
        case DW_FORM_ref_udata:
            v->cls = DW_CLASS_REFERENCE;
            v->u   = unit->offset + (form == DW_FORM_ref_udata ? dw_uleb(c)
                                                               : dw_uint(c, form == DW_FORM_ref1   ? 1
                                                                            : form == DW_FORM_ref2 ? 2
                                                                            : form == DW_FORM_ref4 ? 4
                                                                                                   : 8));
            break;
        case DW_FORM_ref_addr:
            v->cls = DW_CLASS_REFERENCE;
            v->u   = unit->version <= 2 ? dw_uint(c, unit->address_size) : dw_offset(c, unit->is64);
            break;
        case DW_FORM_ref_sup4:
            dw_u32(c);
            break;
        case DW_FORM_ref_sup8:
            dw_u64(c);
            break;
        case DW_FORM_ref_sig8:
            v->cls = DW_CLASS_SIGNATURE;
            v->u   = dw_u64(c);
            break;
        case DW_FORM_block1:
        case DW_FORM_block2:
        case DW_FORM_block4:
        case DW_FORM_block:
        case DW_FORM_exprloc:
            v->size  = form == DW_FORM_block1   ? dw_u8(c)
                       : form == DW_FORM_block2 ? dw_u16(c)
                       : form == DW_FORM_block4 ? dw_u32(c)
                                                : dw_uleb(c);
            v->cls   = DW_CLASS_BLOCK;
            v->block = c->p;
            dw_skip(c, v->size);
            break;
        case DW_FORM_flag:
            v->cls = DW_CLASS_FLAG;
            v->u   = dw_u8(c) != 0;
            break;
        case DW_FORM_flag_present:
            v->cls = DW_CLASS_FLAG;
            v->u   = 1;
            break;
        case DW_FORM_sec_offset:
            v->cls = DW_CLASS_OFFSET;
            v->u   = dw_offset(c, unit->is64);
            break;
        case DW_FORM_rnglistx:
        case DW_FORM_loclistx:
            index  = dw_uleb(c);
            v->cls = DW_CLASS_OFFSET;
            if(form == DW_FORM_rnglistx)
            {
                if(!list_index(dw, unit, DW_SECTION_RNGLISTS, unit->rnglists_base, index, &v->u))
                    v->cls = DW_CLASS_NONE;
            }
            else if(!list_index(dw, unit, DW_SECTION_LOCLISTS, unit->loclists_base, index, &v->u))
                v->cls = DW_CLASS_NONE;
            break;
        case DW_FORM_indirect:
        {
            uint64_t actual = dw_uleb(c);

            if(actual == DW_FORM_indirect || actual == DW_FORM_implicit_const || c->error) return false;

            return read_form(dw, unit, c, (uint16_t)actual, 0, v);
        }
        default:
            // A form this reader does not know has a size it cannot know: the rest of the entry cannot be read.
            c->error = true;
            return false;
    }

    return !c->error;
}

bool dwarf_read_form(const dwarf *dw, const dw_unit *unit, dw_cursor *c, uint16_t form, int64_t implicit,
                     dw_value *value)
{ return read_form(dw, unit, c, form, implicit, value); }

// ----- Units

static void unit_bases(const dwarf *dw, dw_unit *u, dw_cursor c, const dw_abbrev *a)
{
    for(uint32_t i = 0; i < a->count; i++)
    {
        const dw_attr_spec *spec = &u->abbrevs->specs[a->first + i];
        dw_value            v;

        if(!read_form(dw, u, &c, spec->form, spec->implicit, &v)) return;

        if(spec->name == DW_AT_str_offsets_base)
            u->str_offsets_base = v.u;
        else if(spec->name == DW_AT_addr_base)
            u->addr_base = v.u;
        else if(spec->name == DW_AT_rnglists_base)
            u->rnglists_base = v.u;
        else if(spec->name == DW_AT_loclists_base)
            u->loclists_base = v.u;
    }
}

static void unit_attributes(const dwarf *dw, dw_unit *u, dw_cursor c, const dw_abbrev *a)
{
    for(uint32_t i = 0; i < a->count; i++)
    {
        const dw_attr_spec *spec = &u->abbrevs->specs[a->first + i];
        dw_value            v;

        if(!read_form(dw, u, &c, spec->form, spec->implicit, &v)) return;

        switch(spec->name)
        {
            case DW_AT_name:
                u->name = v.str;
                break;
            case DW_AT_comp_dir:
                u->comp_dir = v.str;
                break;
            case DW_AT_producer:
                u->producer = v.str;
                break;
            case DW_AT_language:
                u->language = (uint16_t)v.u;
                break;
            case DW_AT_low_pc:
                if(v.cls == DW_CLASS_ADDRESS) u->base_address = v.u;
                break;
            case DW_AT_stmt_list:
                u->has_lines = v.cls == DW_CLASS_OFFSET || v.cls == DW_CLASS_CONSTANT;
                u->stmt_list = v.u;
                break;
        }
    }
}

static bool read_unit(dwarf *dw, dw_cursor *c, dw_unit *u)
{
    memset(u, 0, sizeof(*u));
    u->offset = dw_tell(c);

    uint64_t length = dw_initial_length(c, &u->is64);

    if(c->error || !length) return false;

    u->end     = dw_tell(c) + length;
    u->version = dw_u16(c);

    uint64_t abbrev_offset;

    if(u->version >= 5)
    {
        u->type         = dw_u8(c);
        u->address_size = dw_u8(c);
        abbrev_offset   = dw_offset(c, u->is64);

        if(u->type == DW_UT_skeleton || u->type == DW_UT_split_compile)
            dw_u64(c);
        else if(u->type == DW_UT_type || u->type == DW_UT_split_type)
        {
            dw_u64(c);
            dw_offset(c, u->is64);
        }
    }
    else
    {
        u->type         = DW_UT_compile;
        abbrev_offset   = dw_offset(c, u->is64);
        u->address_size = dw_u8(c);
    }

    if(c->error || u->version < 2 || u->version > 5 || (u->address_size != 4 && u->address_size != 8)) return false;

    u->die_offset = dw_tell(c);
    u->abbrevs    = read_abbrevs(dw, abbrev_offset);

    if(!u->abbrevs) return false;

    // DWARF 5's tables have a header before their first entry, which the bases skip when the unit gives none.
    unsigned header     = u->is64 ? 16 : 8;
    u->str_offsets_base = u->version >= 5 ? header : 0;
    u->addr_base        = u->version >= 5 ? header : 0;
    u->rnglists_base    = u->version >= 5 ? header + 4 : 0;
    u->loclists_base    = u->version >= 5 ? header + 4 : 0;

    dw_cursor        entry = *c;
    uint64_t         code  = dw_uleb(&entry);
    const dw_abbrev *a     = find_abbrev(u->abbrevs, code);

    if(a)
    {
        // The bases first, as an attribute may come before the base it needs.
        unit_bases(dw, u, entry, a);
        unit_attributes(dw, u, entry, a);
    }

    dw_skip(c, u->end - dw_tell(c));

    return true;
}

bool dwarf_open(dwarf *dw, const dw_section sections[DW_SECTION_COUNT])
{
    memset(dw, 0, sizeof(*dw));
    memcpy(dw->sections, sections, sizeof(dw->sections));

    dw_cursor c;
    size_t    room = 0;

    cursor_at(&c, dw, DW_SECTION_INFO, 0);

    while(dw_left(&c) && !c.error)
    {
        if(dw->unit_count == room)
        {
            room           = room ? room * 2 : 16;
            dw_unit *units = realloc(dw->units, room * sizeof(*units));

            if(!units) break;
            dw->units = units;
        }

        if(!read_unit(dw, &c, &dw->units[dw->unit_count])) break;

        dw->unit_count++;
    }

    if(dw->unit_count) return true;

    dwarf_close(dw);
    memcpy(dw->sections, sections, sizeof(dw->sections));

    return false;
}

void dwarf_close(dwarf *dw)
{
    for(size_t i = 0; i < dw->table_count; i++)
    {
        free(dw->tables[i]->list);
        free(dw->tables[i]->specs);
        free(dw->tables[i]);
    }

    free(dw->tables);
    free(dw->units);
    memset(dw, 0, sizeof(*dw));
}

dw_unit *dwarf_unit_at(const dwarf *dw, uint64_t offset)
{
    size_t low = 0, high = dw->unit_count;

    while(low < high)
    {
        size_t mid = (low + high) / 2;

        if(offset < dw->units[mid].offset)
            high = mid;
        else if(offset >= dw->units[mid].end)
            low = mid + 1;
        else
            return &dw->units[mid];
    }

    return NULL;
}

// ----- Entries

bool dwarf_die_at(const dwarf *dw, dw_unit *unit, uint64_t offset, dw_die *die)
{
    dw_cursor c;

    memset(die, 0, sizeof(*die));

    if(offset < unit->die_offset || offset >= unit->end) return false;

    dw_cursor_init(&c, section(dw, DW_SECTION_INFO)->data, unit->end, offset);

    die->unit   = unit;
    die->offset = offset;

    uint64_t code = dw_uleb(&c);

    if(c.error) return false;

    if(!code)
    {
        die->next = dw_tell(&c);
        return true;
    }

    die->abbrev = find_abbrev(unit->abbrevs, code);

    if(!die->abbrev) return false;

    die->tag        = die->abbrev->tag;
    die->children   = die->abbrev->children;
    die->attributes = dw_tell(&c);

    for(uint32_t i = 0; i < die->abbrev->count; i++)
    {
        const dw_attr_spec *spec = &unit->abbrevs->specs[die->abbrev->first + i];
        dw_value            v;

        if(!read_form(dw, unit, &c, spec->form, spec->implicit, &v)) return false;
    }

    die->next = dw_tell(&c);

    return true;
}

bool dwarf_unit_die(const dwarf *dw, dw_unit *unit, dw_die *die)
{ return dwarf_die_at(dw, unit, unit->die_offset, die); }

bool dwarf_attrs(const dwarf *dw, const dw_die *die, bool (*visit)(const dw_value *value, void *context), void *context)
{
    if(!die->abbrev) return false;

    dw_cursor c;

    dw_cursor_init(&c, section(dw, DW_SECTION_INFO)->data, die->unit->end, die->attributes);

    for(uint32_t i = 0; i < die->abbrev->count; i++)
    {
        const dw_attr_spec *spec = &die->unit->abbrevs->specs[die->abbrev->first + i];
        dw_value            v;

        if(!read_form(dw, die->unit, &c, spec->form, spec->implicit, &v)) return false;

        v.name = spec->name;

        if(!visit(&v, context)) break;
    }

    return true;
}

bool dwarf_attr(const dwarf *dw, const dw_die *die, uint16_t name, dw_value *value)
{
    if(!die->abbrev) return false;

    dw_cursor c;

    dw_cursor_init(&c, section(dw, DW_SECTION_INFO)->data, die->unit->end, die->attributes);

    for(uint32_t i = 0; i < die->abbrev->count; i++)
    {
        const dw_attr_spec *spec = &die->unit->abbrevs->specs[die->abbrev->first + i];

        if(!read_form(dw, die->unit, &c, spec->form, spec->implicit, value)) return false;

        if(spec->name == name)
        {
            value->name = name;
            return value->cls != DW_CLASS_NONE;
        }
    }

    return false;
}

const char *dwarf_attr_string(const dwarf *dw, const dw_die *die, uint16_t name)
{
    dw_value v;

    return dwarf_attr(dw, die, name, &v) && v.cls == DW_CLASS_STRING ? v.str : NULL;
}

uint64_t dwarf_attr_uint(const dwarf *dw, const dw_die *die, uint16_t name, uint64_t otherwise)
{
    dw_value v;

    if(!dwarf_attr(dw, die, name, &v)) return otherwise;

    switch(v.cls)
    {
        case DW_CLASS_CONSTANT:
        case DW_CLASS_SIGNED:
        case DW_CLASS_FLAG:
        case DW_CLASS_ADDRESS:
        case DW_CLASS_OFFSET:
        case DW_CLASS_REFERENCE:
            return v.u;
        default:
            return otherwise;
    }
}

bool dwarf_attr_die(const dwarf *dw, const dw_die *die, uint16_t name, dw_die *target)
{
    dw_value v;

    if(!dwarf_attr(dw, die, name, &v) || v.cls != DW_CLASS_REFERENCE) return false;

    dw_unit *unit = v.u >= die->unit->offset && v.u < die->unit->end ? die->unit : dwarf_unit_at(dw, v.u);

    return unit && dwarf_die_at(dw, unit, v.u, target) && target->tag;
}

bool dwarf_sibling(const dwarf *dw, const dw_die *die, dw_die *sibling)
{
    if(!die->children) return dwarf_die_at(dw, die->unit, die->next, sibling);

    dw_value v;

    if(dwarf_attr(dw, die, DW_AT_sibling, &v) && v.cls == DW_CLASS_REFERENCE && v.u > die->offset)
        return dwarf_die_at(dw, die->unit, v.u, sibling);

    uint64_t offset = die->next;
    int      depth  = 1;
    dw_die   child;

    while(depth > 0)
    {
        if(!dwarf_die_at(dw, die->unit, offset, &child)) return false;

        offset = child.next;

        if(!child.tag)
            depth--;
        else if(child.children)
            depth++;
    }

    return dwarf_die_at(dw, die->unit, offset, sibling);
}

void dwarf_walk_start(dw_walk *walk, const dwarf *dw, dw_unit *unit)
{
    walk->dw     = dw;
    walk->unit   = unit;
    walk->offset = unit->die_offset;
    walk->depth  = 0;
}

bool dwarf_walk_next(dw_walk *walk, dw_die *die, int *depth)
{
    for(;;)
    {
        if(walk->offset >= walk->unit->end || walk->depth < 0) return false;
        if(!dwarf_die_at(walk->dw, walk->unit, walk->offset, die)) return false;

        walk->offset = die->next;

        if(!die->tag)
        {
            walk->depth--;
            continue;
        }

        *depth = walk->depth;

        if(die->children) walk->depth++;

        return true;
    }
}

// ----- Ranges and location lists

static size_t add_range(dw_range *out, size_t max, size_t count, uint64_t low, uint64_t high)
{
    if(low >= high) return count;
    if(count < max) out[count] = (dw_range){low, high};

    return count + 1;
}

size_t dwarf_range_list(const dwarf *dw, const dw_unit *unit, uint64_t offset, dw_range *out, size_t max)
{
    dw_cursor c;
    size_t    count = 0;
    uint64_t  base  = unit->base_address;
    unsigned  size  = unit->address_size;
    uint64_t  ones  = size == 8 ? ~(uint64_t)0 : 0xFFFFFFFF;

    if(unit->version < 5)
    {
        cursor_at(&c, dw, DW_SECTION_RANGES, offset);

        for(;;)
        {
            uint64_t begin = dw_uint(&c, size), end = dw_uint(&c, size);

            if(c.error || (!begin && !end)) return count;

            if(begin == ones)
                base = end;
            else
                count = add_range(out, max, count, base + begin, base + end);
        }
    }

    cursor_at(&c, dw, DW_SECTION_RNGLISTS, offset);

    for(;;)
    {
        uint8_t  kind = dw_u8(&c);
        uint64_t a, b;

        if(c.error) return count;

        switch(kind)
        {
            case 0:  // DW_RLE_end_of_list
                return count;
            case 1:  // DW_RLE_base_addressx
                if(!dwarf_address(dw, unit, dw_uleb(&c), &base)) return count;
                break;
            case 2:  // DW_RLE_startx_endx
                a = dw_uleb(&c);
                b = dw_uleb(&c);
                if(!dwarf_address(dw, unit, a, &a) || !dwarf_address(dw, unit, b, &b)) return count;
                count = add_range(out, max, count, a, b);
                break;
            case 3:  // DW_RLE_startx_length
                a = dw_uleb(&c);
                b = dw_uleb(&c);
                if(!dwarf_address(dw, unit, a, &a)) return count;
                count = add_range(out, max, count, a, a + b);
                break;
            case 4:  // DW_RLE_offset_pair
                a     = dw_uleb(&c);
                b     = dw_uleb(&c);
                count = add_range(out, max, count, base + a, base + b);
                break;
            case 5:  // DW_RLE_base_address
                base = dw_uint(&c, size);
                break;
            case 6:  // DW_RLE_start_end
                a     = dw_uint(&c, size);
                b     = dw_uint(&c, size);
                count = add_range(out, max, count, a, b);
                break;
            case 7:  // DW_RLE_start_length
                a     = dw_uint(&c, size);
                b     = dw_uleb(&c);
                count = add_range(out, max, count, a, a + b);
                break;
            default:
                return count;
        }
    }
}

size_t dwarf_ranges(const dwarf *dw, const dw_die *die, dw_range *out, size_t max)
{
    dw_value low, high, list;

    if(dwarf_attr(dw, die, DW_AT_ranges, &list) && (list.cls == DW_CLASS_OFFSET || list.cls == DW_CLASS_CONSTANT))
    {
        uint64_t offset = list.u;

        // DWARF 5's DW_FORM_sec_offset counts from the section's start; an index was resolved already.
        return dwarf_range_list(dw, die->unit, offset, out, max);
    }

    if(!dwarf_attr(dw, die, DW_AT_low_pc, &low) || low.cls != DW_CLASS_ADDRESS) return 0;
    if(!dwarf_attr(dw, die, DW_AT_high_pc, &high)) return 0;

    uint64_t end = high.cls == DW_CLASS_ADDRESS ? high.u : low.u + high.u;

    return add_range(out, max, 0, low.u, end);
}

bool dwarf_location_at(const dwarf *dw, const dw_unit *unit, uint64_t offset, uint64_t address,
                       const uint8_t **expression, size_t *size)
{
    dw_cursor c;
    uint64_t  base  = unit->base_address;
    unsigned  asize = unit->address_size;
    uint64_t  ones  = asize == 8 ? ~(uint64_t)0 : 0xFFFFFFFF;

    if(unit->version < 5)
    {
        cursor_at(&c, dw, DW_SECTION_LOC, offset);

        for(;;)
        {
            uint64_t begin = dw_uint(&c, asize), end = dw_uint(&c, asize);

            if(c.error || (!begin && !end)) return false;

            if(begin == ones)
            {
                base = end;
                continue;
            }

            uint16_t       length = dw_u16(&c);
            const uint8_t *at     = c.p;

            dw_skip(&c, length);

            if(c.error) return false;

            if(address >= base + begin && address < base + end)
            {
                *expression = at;
                *size       = length;
                return true;
            }
        }
    }

    cursor_at(&c, dw, DW_SECTION_LOCLISTS, offset);

    // DW_LLE_default_location applies where no other entry does.
    const uint8_t *fallback      = NULL;
    size_t         fallback_size = 0;

    for(;;)
    {
        uint8_t  kind = dw_u8(&c);
        uint64_t a = 0, b = 0;
        bool     is_default = false;

        if(c.error) return false;

        switch(kind)
        {
            case 0:  // DW_LLE_end_of_list
                *expression = fallback;
                *size       = fallback_size;
                return fallback != NULL;
            case 1:  // DW_LLE_base_addressx
                if(!dwarf_address(dw, unit, dw_uleb(&c), &base)) return false;
                continue;
            case 2:  // DW_LLE_startx_endx
                a = dw_uleb(&c);
                b = dw_uleb(&c);
                if(!dwarf_address(dw, unit, a, &a) || !dwarf_address(dw, unit, b, &b)) return false;
                break;
            case 3:  // DW_LLE_startx_length
                a = dw_uleb(&c);
                b = dw_uleb(&c);
                if(!dwarf_address(dw, unit, a, &a)) return false;
                b += a;
                break;
            case 4:  // DW_LLE_offset_pair
                a = base + dw_uleb(&c);
                b = base + dw_uleb(&c);
                break;
            case 5:  // DW_LLE_default_location
                is_default = true;
                break;
            case 6:  // DW_LLE_base_address
                base = dw_uint(&c, asize);
                continue;
            case 7:  // DW_LLE_start_end
                a = dw_uint(&c, asize);
                b = dw_uint(&c, asize);
                break;
            case 8:  // DW_LLE_start_length
                a = dw_uint(&c, asize);
                b = a + dw_uleb(&c);
                break;
            default:
                return false;
        }

        uint64_t       length = dw_uleb(&c);
        const uint8_t *at     = c.p;

        dw_skip(&c, length);

        if(c.error) return false;

        if(is_default)
        {
            fallback      = at;
            fallback_size = (size_t)length;
        }
        else if(address >= a && address < b)
        {
            *expression = at;
            *size       = (size_t)length;
            return true;
        }
    }
}