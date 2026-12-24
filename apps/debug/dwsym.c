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
 * @file dwsym.c
 * @brief DWARF's functions, inlined calls, lexical scopes and variables read into DEBUG's model, with C++ names
 * demangled, and the queries on them: the function at an address, a function or a variable by name, where a function's
 * body starts.
 */

#include <stdlib.h>
#include <string.h>

#include "dbginfo.h"
#include "demangle.h"

#define MAX_DEPTH  256
#define MAX_RANGES 256
#define MAX_ORIGIN 8  ///< Links of DW_AT_abstract_origin and DW_AT_specification followed for a name.

enum
{
    DW_OP_addr  = 0x03,
    DW_OP_addrx = 0xa1,
};

static bool grow(void **array, size_t count, size_t size)
{
    if(count && (count & (count - 1))) return true;

    void *bigger = realloc(*array, (count ? count * 2 : 32) * size);

    if(!bigger) return false;

    *array = bigger;

    return true;
}

/** What an entry says of itself or through the entries it completes (abstract origin, specification). */
typedef struct
{
    const char *name;
    const char *linkage_name;
    uint64_t    decl_file;
    uint32_t    decl_unit;  ///< The unit decl_file numbers a file of: the origin's may be another.
    uint64_t    decl_line;
    uint64_t    type_die;
    bool        external;
    bool        declaration;
} described;

static void describe(const dbg_info *info, const dw_die *start, described *d)
{
    dw_die die = *start;

    memset(d, 0, sizeof(*d));
    d->decl_unit   = (uint32_t)(die.unit - info->dw.units);
    d->declaration = dwarf_attr_uint(&info->dw, &die, DW_AT_declaration, 0) != 0;

    for(int link = 0; link < MAX_ORIGIN; link++)
    {
        const dwarf *dw = &info->dw;

        if(!d->name) d->name = dwarf_attr_string(dw, &die, DW_AT_name);
        if(!d->linkage_name) d->linkage_name = dwarf_attr_string(dw, &die, DW_AT_linkage_name);
        if(!d->linkage_name) d->linkage_name = dwarf_attr_string(dw, &die, DW_AT_MIPS_linkage_name);

        if(!d->decl_line)
        {
            d->decl_line = dwarf_attr_uint(dw, &die, DW_AT_decl_line, 0);
            d->decl_file = dwarf_attr_uint(dw, &die, DW_AT_decl_file, UINT64_MAX);
            d->decl_unit = (uint32_t)(die.unit - info->dw.units);
        }

        if(!d->type_die) d->type_die = dwarf_attr_uint(dw, &die, DW_AT_type, 0);
        if(dwarf_attr_uint(dw, &die, DW_AT_external, 0)) d->external = true;

        dw_die next;

        if(!dwarf_attr_die(dw, &die, DW_AT_abstract_origin, &next) &&
           !dwarf_attr_die(dw, &die, DW_AT_specification, &next))
            break;

        die = next;
    }
}

static dbg_location location_of(const dbg_info *info, const dw_die *die, uint16_t name)
{
    dbg_location location = {.kind = DBG_LOCATION_NONE, .unit = (uint32_t)(die->unit - info->dw.units)};
    dw_value     v;

    if(!dwarf_attr(&info->dw, die, name, &v)) return location;

    if(v.cls == DW_CLASS_BLOCK)
    {
        location.kind       = DBG_LOCATION_EXPRESSION;
        location.expression = v.block;
        location.size       = v.size;
    }
    else if(v.cls == DW_CLASS_OFFSET || v.cls == DW_CLASS_CONSTANT)
    {
        location.kind = DBG_LOCATION_LIST;
        location.list = v.u;
    }

    return location;
}

/** The address of a variable at a fixed place, from an expression of DW_OP_addr or DW_OP_addrx alone. */
static uint64_t fixed_address(const dbg_info *info, const dw_die *die, const dbg_location *location)
{
    if(location->kind != DBG_LOCATION_EXPRESSION || !location->size) return 0;

    dw_cursor c;
    uint64_t  address = 0;

    dw_cursor_init(&c, location->expression, location->size, 1);

    if(location->expression[0] == DW_OP_addr)
        address = dw_uint(&c, die->unit->address_size);
    else if(location->expression[0] == DW_OP_addrx)
    {
        if(!dwarf_address(&info->dw, die->unit, dw_uleb(&c), &address)) return 0;
    }
    else
        return 0;

    return c.error || dw_left(&c) ? 0 : address;
}

/** Adds @p die's ranges to the model: the first's index and how many in @p count. */
static uint32_t add_ranges(dbg_info *info, const dw_die *die, uint32_t *count)
{
    dw_range ranges[MAX_RANGES];
    size_t   found = dwarf_ranges(&info->dw, die, ranges, MAX_RANGES);
    uint32_t first = (uint32_t)info->range_count;

    *count = 0;

    for(size_t i = 0; i < found && i < MAX_RANGES; i++)
    {
        // Code the linker discarded keeps its ranges at address 0, below every image.
        if(ranges[i].low < info->image_base) continue;
        if(dbg_info_add_range(info, ranges[i].low, ranges[i].high) != DBG_NONE) (*count)++;
    }

    return first;
}

static const char *display_name(dbg_info *info, const described *d)
{
    if(d->linkage_name)
    {
        char *demangled = dbg_demangle(d->linkage_name);

        if(demangled)
        {
            const char *kept = dbg_info_keep(info, demangled, SIZE_MAX);

            free(demangled);

            if(kept) return kept;
        }
    }

    return d->name ? d->name : d->linkage_name;
}

static uint32_t add_function(dbg_info *info, const dw_die *die, uint32_t parent)
{
    uint32_t count, first = add_ranges(info, die, &count);

    if(!count || !grow((void **)&info->functions, info->function_count, sizeof(*info->functions))) return DBG_NONE;

    described     d;
    dbg_function *f    = &info->functions[info->function_count];
    uint32_t      unit = (uint32_t)(die->unit - info->dw.units);

    describe(info, die, &d);
    memset(f, 0, sizeof(*f));
    f->name         = d.name;
    f->linkage_name = d.linkage_name;
    f->display_name = display_name(info, &d);
    f->first_range  = first;
    f->range_count  = count;
    f->entry        = dwarf_attr_uint(&info->dw, die, DW_AT_entry_pc, info->ranges[first].low);
    f->unit         = unit;
    f->decl_file    = d.decl_file == UINT64_MAX ? DBG_NONE : dbg_unit_file(info, d.decl_unit, d.decl_file);
    f->decl_line    = (uint32_t)d.decl_line;
    f->parent       = parent;
    f->external     = d.external;
    f->frame_base   = location_of(info, die, DW_AT_frame_base);
    f->type_die     = d.type_die;
    f->type         = DBG_NONE;
    f->die          = die->offset;
    f->call_file    = DBG_NONE;

    if(die->tag == DW_TAG_inlined_subroutine)
    {
        uint64_t call_file = dwarf_attr_uint(&info->dw, die, DW_AT_call_file, UINT64_MAX);

        f->inlined     = true;
        f->depth       = parent != DBG_NONE ? (uint16_t)(info->functions[parent].depth + 1) : 1;
        f->call_file   = call_file == UINT64_MAX ? DBG_NONE : dbg_unit_file(info, unit, call_file);
        f->call_line   = (uint32_t)dwarf_attr_uint(&info->dw, die, DW_AT_call_line, 0);
        f->call_column = (uint32_t)dwarf_attr_uint(&info->dw, die, DW_AT_call_column, 0);

        // The entry of an inlined call is where it starts, which DW_AT_entry_pc gives when its ranges do not.
        dw_value entry;

        if(dwarf_attr(&info->dw, die, DW_AT_entry_pc, &entry) && entry.cls == DW_CLASS_CONSTANT)
            f->entry = info->ranges[first].low + entry.u;
    }

    if(!f->frame_base.kind && parent != DBG_NONE) f->frame_base = info->functions[parent].frame_base;

    return (uint32_t)info->function_count++;
}

static uint32_t add_scope(dbg_info *info, const dw_die *die, uint32_t function, uint32_t parent)
{
    uint32_t count, first = add_ranges(info, die, &count);

    if(!count || !grow((void **)&info->scopes, info->scope_count, sizeof(*info->scopes))) return DBG_NONE;

    info->scopes[info->scope_count] = (dbg_scope){function, parent, first, count};

    return (uint32_t)info->scope_count++;
}

static void add_variable(dbg_info *info, const dw_die *die, uint32_t function, uint32_t scope)
{
    described d;

    describe(info, die, &d);

    // A declaration is completed elsewhere, by the entry that defines it.
    if(d.declaration || !d.name) return;

    dbg_location      location = location_of(info, die, DW_AT_location);
    uint64_t          address  = fixed_address(info, die, &location);
    dbg_variable_kind kind;

    if(die->tag == DW_TAG_formal_parameter)
        kind = DBG_VARIABLE_ARGUMENT;
    else if(function == DBG_NONE)
        kind = d.external ? DBG_VARIABLE_GLOBAL : DBG_VARIABLE_STATIC;
    else
        kind = address ? DBG_VARIABLE_STATIC : DBG_VARIABLE_LOCAL;

    // A global the linker discarded.
    if((kind == DBG_VARIABLE_GLOBAL || kind == DBG_VARIABLE_STATIC) && location.kind && !address) return;
    if(!grow((void **)&info->variables, info->variable_count, sizeof(*info->variables))) return;

    dbg_variable *v = &info->variables[info->variable_count++];

    memset(v, 0, sizeof(*v));
    v->name         = d.name;
    v->linkage_name = d.linkage_name;
    v->kind         = kind;
    v->function     = function;
    v->scope        = scope;
    v->unit         = (uint32_t)(die->unit - info->dw.units);
    v->decl_file    = d.decl_file == UINT64_MAX ? DBG_NONE : dbg_unit_file(info, d.decl_unit, d.decl_file);
    v->decl_line    = (uint32_t)d.decl_line;
    v->location     = location;
    v->address      = address;
    v->type_die     = d.type_die;
    v->type         = DBG_NONE;
    v->die          = die->offset;
}

static void add_symbols(dbg_info *info)
{
    for(size_t i = 0; i < info->function_count; i++)
    {
        const dbg_function *f = &info->functions[i];

        if(f->inlined) continue;
        if(!grow((void **)&info->symbols, info->symbol_count, sizeof(*info->symbols))) return;

        const dbg_range *r = &info->ranges[f->first_range];

        info->symbols[info->symbol_count++] = (dbg_symbol){
            .name = f->display_name, .address = r->low, .size = r->high - r->low, .kind = DBG_SYMBOL_FUNCTION};
    }

    for(size_t i = 0; i < info->variable_count; i++)
    {
        const dbg_variable *v = &info->variables[i];

        if(!v->address) continue;
        if(!grow((void **)&info->symbols, info->symbol_count, sizeof(*info->symbols))) return;

        info->symbols[info->symbol_count++] =
            (dbg_symbol){.name = v->name, .address = v->address, .kind = DBG_SYMBOL_DATA};
    }
}

bool dbg_dwarf_symbols(dbg_info *info)
{
    // What holds the entries of each depth: the function or inlined call, and the scope.
    uint32_t functions[MAX_DEPTH], scopes[MAX_DEPTH];

    for(size_t u = 0; u < info->dw.unit_count; u++)
    {
        dw_walk walk;
        dw_die  die;
        int     depth;
        int     skip_below = MAX_DEPTH;  ///< Entries below an abstract or declared function are not code.

        dwarf_walk_start(&walk, &info->dw, &info->dw.units[u]);

        while(dwarf_walk_next(&walk, &die, &depth))
        {
            if(depth >= MAX_DEPTH) continue;
            if(depth <= skip_below) skip_below = MAX_DEPTH;
            if(depth > skip_below) continue;

            uint32_t function = depth ? functions[depth - 1] : DBG_NONE;
            uint32_t scope    = depth ? scopes[depth - 1] : DBG_NONE;

            functions[depth] = function;
            scopes[depth]    = scope;

            switch(die.tag)
            {
                case DW_TAG_subprogram:
                case DW_TAG_inlined_subroutine:
                {
                    uint32_t added =
                        add_function(info, &die, die.tag == DW_TAG_inlined_subroutine ? function : DBG_NONE);

                    if(added == DBG_NONE) skip_below = depth;

                    functions[depth] = added;
                    scopes[depth]    = DBG_NONE;
                    break;
                }
                case DW_TAG_lexical_block:
                {
                    uint32_t added = add_scope(info, &die, function, scope);

                    if(added != DBG_NONE) scopes[depth] = added;
                    break;
                }
                case DW_TAG_variable:
                case DW_TAG_formal_parameter:
                    // Parameters of subroutine types and of declarations are not variables.
                    if(die.tag == DW_TAG_formal_parameter && function == DBG_NONE) break;
                    add_variable(info, &die, function, scope);
                    break;
            }
        }
    }

    add_symbols(info);

    return true;
}

// ----- Queries

bool dbg_function_holds(const dbg_info *info, const dbg_function *function, uint64_t address)
{
    for(uint32_t r = 0; r < function->range_count; r++)
    {
        const dbg_range *range = &info->ranges[function->first_range + r];

        if(address >= range->low && address < range->high) return true;
    }

    return false;
}

const dbg_function *dbg_function_at(const dbg_info *info, uint64_t address)
{
    const dbg_function *best = NULL;

    for(size_t i = 0; i < info->function_count; i++)
    {
        const dbg_function *f = &info->functions[i];

        if((!best || f->depth > best->depth) && dbg_function_holds(info, f, address)) best = f;
    }

    return best;
}

const dbg_function *dbg_function_named(const dbg_info *info, const char *name)
{
    // A name as written, then the shown name without its parameters: "area" or "shapes::rectangle::area".
    for(size_t i = 0; i < info->function_count; i++)
    {
        const dbg_function *f = &info->functions[i];

        if(f->inlined) continue;
        if((f->name && !strcmp(f->name, name)) || (f->linkage_name && !strcmp(f->linkage_name, name)) ||
           (f->display_name && !strcmp(f->display_name, name)))
            return f;
    }

    size_t length = strlen(name);

    for(size_t i = 0; i < info->function_count; i++)
    {
        const dbg_function *f = &info->functions[i];

        if(!f->inlined && f->display_name && !strncmp(f->display_name, name, length) && f->display_name[length] == '(')
            return f;
    }

    return NULL;
}

uint64_t dbg_function_body(const dbg_info *info, const dbg_function *function)
{
    const dbg_range *range      = &info->ranges[function->first_range];
    uint64_t         second     = 0;
    uint32_t         first_line = 0;

    for(size_t i = 0; i < info->row_count; i++)
    {
        const dbg_row *row = &info->rows[i];

        if(row->address < range->low || row->address >= range->high || row->flags & DBG_ROW_END_SEQUENCE) continue;
        if(row->flags & DBG_ROW_PROLOGUE_END) return row->address;

        // Without the mark, the second line of the function: its first is the opening of its body.
        if(!first_line)
            first_line = row->line;
        else if(!second && row->line != first_line && row->address > range->low)
            second = row->address;
    }

    // A function written on one line has one row and, in CodeView, no mark: its body is where the ranges of its
    // arguments and locals begin, after the prologue that put them in place.
    if(second) return second;

    return function->body > function->entry && function->body < range->high ? function->body : function->entry;
}

const dbg_variable *dbg_variable_named(const dbg_info *info, const char *name)
{
    for(size_t i = 0; i < info->variable_count; i++)
    {
        const dbg_variable *v = &info->variables[i];

        if((v->kind == DBG_VARIABLE_GLOBAL || v->kind == DBG_VARIABLE_STATIC) &&
           ((v->name && !strcmp(v->name, name)) || (v->linkage_name && !strcmp(v->linkage_name, name))))
            return v;
    }

    return NULL;
}

uint32_t dbg_function_index(const dbg_info *info, const dbg_function *function)
{ return function ? (uint32_t)(function - info->functions) : DBG_NONE; }