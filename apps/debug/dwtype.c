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
 * @file dwtype.c
 * @brief DWARF's types read into DEBUG's model: base types, typedefs, qualifiers, pointers and references, arrays,
 * enumerations, structures, unions and classes with their bases, members, bit fields and template parameters, and
 * functions' types; the types of functions and variables; and types written as C and C++ write them.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dbginfo.h"

#define MAX_DEPTH 256
#define MAX_NEST  32  ///< Types within types followed when writing one.

static bool grow(void **array, size_t count, size_t size)
{
    if(count && (count & (count - 1))) return true;

    void *bigger = realloc(*array, (count ? count * 2 : 64) * size);

    if(!bigger) return false;

    *array = bigger;

    return true;
}

static bool is_type(uint16_t tag, dbg_type_kind *kind)
{
    switch(tag)
    {
        case DW_TAG_base_type:
            *kind = DBG_TYPE_BASE;
            return true;
        case DW_TAG_unspecified_type:
            *kind = DBG_TYPE_UNSPECIFIED;
            return true;
        case DW_TAG_typedef:
            *kind = DBG_TYPE_TYPEDEF;
            return true;
        case DW_TAG_const_type:
            *kind = DBG_TYPE_CONST;
            return true;
        case DW_TAG_volatile_type:
            *kind = DBG_TYPE_VOLATILE;
            return true;
        case DW_TAG_restrict_type:
            *kind = DBG_TYPE_RESTRICT;
            return true;
        case DW_TAG_atomic_type:
            *kind = DBG_TYPE_ATOMIC;
            return true;
        case DW_TAG_pointer_type:
            *kind = DBG_TYPE_POINTER;
            return true;
        case DW_TAG_reference_type:
            *kind = DBG_TYPE_REFERENCE;
            return true;
        case DW_TAG_rvalue_reference_type:
            *kind = DBG_TYPE_RVALUE_REFERENCE;
            return true;
        case DW_TAG_ptr_to_member_type:
            *kind = DBG_TYPE_POINTER_TO_MEMBER;
            return true;
        case DW_TAG_array_type:
            *kind = DBG_TYPE_ARRAY;
            return true;
        case DW_TAG_enumeration_type:
            *kind = DBG_TYPE_ENUMERATION;
            return true;
        case DW_TAG_structure_type:
            *kind = DBG_TYPE_STRUCTURE;
            return true;
        case DW_TAG_union_type:
            *kind = DBG_TYPE_UNION;
            return true;
        case DW_TAG_class_type:
            *kind = DBG_TYPE_CLASS;
            return true;
        case DW_TAG_subroutine_type:
            *kind = DBG_TYPE_FUNCTION;
            return true;
        default:
            return false;
    }
}

static bool is_cxx(uint16_t language)
{
    return language == DW_LANG_C_plus_plus || language == DW_LANG_C_plus_plus_11 ||
           language == DW_LANG_C_plus_plus_14 || language == DW_LANG_C_plus_plus_17 ||
           language == DW_LANG_C_plus_plus_20;
}

/** While reading: the entries the types and members refer to, resolved once every type is read. */
typedef struct
{
    uint64_t *type_targets;    ///< Each type's DW_AT_type entry, 0 for none.
    uint64_t *member_targets;  ///< Each member's.
} pending;

static uint32_t add_member(dbg_info *info, pending *p, const dbg_member *member, uint64_t target)
{
    if(!grow((void **)&info->members, info->member_count, sizeof(*info->members)) ||
       !grow((void **)&p->member_targets, info->member_count, sizeof(*p->member_targets)))
        return DBG_NONE;

    info->members[info->member_count]     = *member;
    p->member_targets[info->member_count] = target;

    return (uint32_t)info->member_count++;
}

/** A constant attribute as a signed number, a block of up to eight bytes read as one. */
static bool signed_value(const dwarf *dw, const dw_die *die, uint16_t name, int64_t *value)
{
    dw_value v;

    if(!dwarf_attr(dw, die, name, &v)) return false;

    if(v.cls == DW_CLASS_SIGNED || v.cls == DW_CLASS_CONSTANT)
    {
        *value = v.s;
        return true;
    }

    return false;
}

/** A member's offset: a constant, or DWARF 2's expression DW_OP_plus_uconst n. */
static uint64_t member_offset(const dwarf *dw, const dw_die *die)
{
    dw_value v;

    if(!dwarf_attr(dw, die, DW_AT_data_member_location, &v)) return 0;
    if(v.cls == DW_CLASS_CONSTANT || v.cls == DW_CLASS_SIGNED) return v.u;

    if(v.cls == DW_CLASS_BLOCK && v.size > 1 && v.block[0] == 0x23)
    {
        dw_cursor c;

        dw_cursor_init(&c, v.block, v.size, 1);
        return dw_uleb(&c);
    }

    return 0;
}

static void read_members(dbg_info *info, pending *p, const dw_die *parent, dbg_type *type)
{
    const dwarf *dw = &info->dw;
    dw_die       child;

    type->first_member = (uint32_t)info->member_count;

    if(!parent->children || !dwarf_die_at(dw, parent->unit, parent->next, &child)) return;

    while(child.tag)
    {
        dbg_member m      = {.type = DBG_NONE};
        uint64_t   target = dwarf_attr_uint(dw, &child, DW_AT_type, 0);
        bool       add    = true;

        m.name       = dwarf_attr_string(dw, &child, DW_AT_name);
        m.artificial = dwarf_attr_uint(dw, &child, DW_AT_artificial, 0) != 0;

        switch(child.tag)
        {
            case DW_TAG_member:
            {
                // Static members are declarations: they have no offset in the structure.
                if(dwarf_attr_uint(dw, &child, DW_AT_declaration, 0))
                {
                    add = false;
                    break;
                }

                m.kind   = DBG_MEMBER_FIELD;
                m.offset = member_offset(dw, &child);

                uint64_t bits = dwarf_attr_uint(dw, &child, DW_AT_bit_size, 0);

                if(bits)
                {
                    uint64_t start = dwarf_attr_uint(dw, &child, DW_AT_data_bit_offset, UINT64_MAX);

                    // DWARF 2 and 3 count the bit offset from the storage unit's most significant bit.
                    if(start == UINT64_MAX)
                    {
                        uint64_t unit = dwarf_attr_uint(dw, &child, DW_AT_byte_size, 0);
                        uint64_t from = dwarf_attr_uint(dw, &child, DW_AT_bit_offset, 0);

                        start = m.offset * 8 + unit * 8 - from - bits;
                    }

                    m.bit_size   = (uint16_t)bits;
                    m.bit_offset = (uint32_t)start;
                    m.offset     = start / 8;
                }

                break;
            }
            case DW_TAG_inheritance:
                m.kind       = DBG_MEMBER_BASE;
                m.offset     = member_offset(dw, &child);
                m.is_virtual = dwarf_attr_uint(dw, &child, DW_AT_virtuality, 0) != 0;
                break;
            case DW_TAG_enumerator:
                m.kind = DBG_MEMBER_ENUMERATOR;
                signed_value(dw, &child, DW_AT_const_value, &m.value);
                break;
            case DW_TAG_subrange_type:
            {
                int64_t count, lower = 0, upper;

                m.kind  = DBG_MEMBER_DIMENSION;
                m.value = -1;
                signed_value(dw, &child, DW_AT_lower_bound, &lower);

                if(signed_value(dw, &child, DW_AT_count, &count))
                    m.value = count;
                else if(signed_value(dw, &child, DW_AT_upper_bound, &upper))
                    m.value = upper - lower + 1;

                target = 0;
                break;
            }
            case DW_TAG_formal_parameter:
                m.kind = DBG_MEMBER_PARAMETER;
                break;
            case DW_TAG_unspecified_parameters:
                m.kind = DBG_MEMBER_VARIADIC;
                break;
            case DW_TAG_template_type_param:
                m.kind = DBG_MEMBER_TEMPLATE_TYPE;
                break;
            case DW_TAG_template_value_param:
                m.kind = DBG_MEMBER_TEMPLATE_VALUE;
                signed_value(dw, &child, DW_AT_const_value, &m.value);
                break;
            default:
                add = false;
                break;
        }

        if(add && add_member(info, p, &m, target) != DBG_NONE) type->member_count++;
        if(!dwarf_sibling(dw, &child, &child)) break;
    }
}

static const char *qualify(dbg_info *info, const char *prefix, const char *name)
{
    if(!prefix || !*prefix || !name) return name;

    size_t length = strlen(prefix) + strlen(name);
    char  *text   = malloc(length + 1);

    if(!text) return name;

    strcpy(text, prefix);
    strcat(text, name);

    const char *kept = dbg_info_keep(info, text, length);

    free(text);

    return kept ? kept : name;
}

static void add_type(dbg_info *info, pending *p, const dw_die *die, dbg_type_kind kind, const char *prefix, bool cxx)
{
    if(!grow((void **)&info->types, info->type_count, sizeof(*info->types)) ||
       !grow((void **)&p->type_targets, info->type_count, sizeof(*p->type_targets)))
        return;

    const dwarf *dw = &info->dw;
    dbg_type    *t  = &info->types[info->type_count];

    memset(t, 0, sizeof(*t));
    t->kind           = kind;
    t->name           = dwarf_attr_string(dw, die, DW_AT_name);
    t->qualified_name = qualify(info, prefix, t->name);
    t->size           = dwarf_attr_uint(dw, die, DW_AT_byte_size, 0);
    t->encoding       = (uint16_t)dwarf_attr_uint(dw, die, DW_AT_encoding, 0);
    t->declaration    = dwarf_attr_uint(dw, die, DW_AT_declaration, 0) != 0;
    t->cxx            = cxx;
    t->die            = die->offset;
    t->target         = DBG_NONE;

    p->type_targets[info->type_count] = dwarf_attr_uint(dw, die, DW_AT_type, 0);

    // A pointer to a member's class is its DW_AT_containing_type; it is kept as its one member.
    if(kind == DBG_TYPE_POINTER_TO_MEMBER)
    {
        dbg_member m = {.kind = DBG_MEMBER_BASE, .type = DBG_NONE};

        t->first_member = (uint32_t)info->member_count;

        if(add_member(info, p, &m, dwarf_attr_uint(dw, die, DW_AT_containing_type, 0)) != DBG_NONE) t->member_count = 1;
    }
    else
        read_members(info, p, die, t);

    if(!t->size && (kind == DBG_TYPE_POINTER || kind == DBG_TYPE_REFERENCE || kind == DBG_TYPE_RVALUE_REFERENCE))
        t->size = die->unit->address_size;

    info->type_count++;
}

static int compare_dies(const void *a, const void *b, void *context)
{
    const uint64_t *dies = context;
    uint64_t        x = dies[*(const uint32_t *)a], y = dies[*(const uint32_t *)b];

    return x < y ? -1 : x > y;
}

/** Sorts the types' indices by their entries, an insertion sort run once over what is nearly in order already. */
static void sort_types(dbg_info *info)
{
    size_t count = info->type_count;

    info->type_dies  = malloc((count ? count : 1) * sizeof(*info->type_dies));
    info->type_order = malloc((count ? count : 1) * sizeof(*info->type_order));

    if(!info->type_dies || !info->type_order) return;

    uint64_t *dies = malloc((count ? count : 1) * sizeof(*dies));

    if(!dies) return;

    for(size_t i = 0; i < count; i++)
    {
        dies[i]             = info->types[i].die;
        info->type_order[i] = (uint32_t)i;
    }

    // The walk reads entries in their order, unit after unit: the indices are sorted already but for safety.
    for(size_t i = 1; i < count; i++)
        for(size_t k = i; k > 0 && compare_dies(&info->type_order[k - 1], &info->type_order[k], dies) > 0; k--)
        {
            uint32_t swap           = info->type_order[k];
            info->type_order[k]     = info->type_order[k - 1];
            info->type_order[k - 1] = swap;
        }

    for(size_t i = 0; i < count; i++) info->type_dies[i] = dies[info->type_order[i]];

    free(dies);
}

uint32_t dbg_type_at_die(const dbg_info *info, uint64_t die)
{
    size_t low = 0, high = info->type_dies ? info->type_count : 0;

    while(low < high)
    {
        size_t mid = (low + high) / 2;

        if(info->type_dies[mid] < die)
            low = mid + 1;
        else if(info->type_dies[mid] > die)
            high = mid;
        else
            return info->type_order[mid];
    }

    return DBG_NONE;
}

bool dbg_dwarf_types(dbg_info *info)
{
    pending     p = {NULL, NULL};
    const char *prefixes[MAX_DEPTH];

    for(size_t u = 0; u < info->dw.unit_count; u++)
    {
        dw_unit *unit = &info->dw.units[u];
        bool     cxx  = is_cxx(unit->language);
        dw_walk  walk;
        dw_die   die;
        int      depth;

        dwarf_walk_start(&walk, &info->dw, unit);

        while(dwarf_walk_next(&walk, &die, &depth))
        {
            if(depth >= MAX_DEPTH) continue;

            const char   *prefix = depth ? prefixes[depth - 1] : "";
            dbg_type_kind kind;

            prefixes[depth] = prefix;

            if(is_type(die.tag, &kind)) add_type(info, &p, &die, kind, cxx ? prefix : NULL, cxx);

            // C++'s scopes name what they hold: namespaces, classes, structures and unions.
            if(cxx && (die.tag == DW_TAG_namespace || die.tag == DW_TAG_class_type ||
                       die.tag == DW_TAG_structure_type || die.tag == DW_TAG_union_type))
            {
                const char *name   = dwarf_attr_string(&info->dw, &die, DW_AT_name);
                const char *full   = qualify(info, prefix, name ? name : "(anonymous namespace)");
                size_t      length = strlen(full);
                char       *scope  = malloc(length + 3);

                if(scope)
                {
                    memcpy(scope, full, length);
                    strcpy(scope + length, "::");
                    prefixes[depth] = dbg_info_keep(info, scope, length + 2);
                    free(scope);

                    if(!prefixes[depth]) prefixes[depth] = prefix;
                }
            }
        }
    }

    sort_types(info);

    // Every reference resolved, now that every type has its index.
    for(size_t i = 0; i < info->type_count; i++)
        info->types[i].target = p.type_targets[i] ? dbg_type_at_die(info, p.type_targets[i]) : DBG_NONE;

    for(size_t i = 0; i < info->member_count; i++)
        info->members[i].type = p.member_targets[i] ? dbg_type_at_die(info, p.member_targets[i]) : DBG_NONE;

    for(size_t i = 0; i < info->function_count; i++)
        info->functions[i].type =
            info->functions[i].type_die ? dbg_type_at_die(info, info->functions[i].type_die) : DBG_NONE;

    for(size_t i = 0; i < info->variable_count; i++)
        info->variables[i].type =
            info->variables[i].type_die ? dbg_type_at_die(info, info->variables[i].type_die) : DBG_NONE;

    free(p.type_targets);
    free(p.member_targets);

    return true;
}

uint32_t dbg_type_named(const dbg_info *info, const char *name)
{
    uint32_t declared = DBG_NONE;

    for(size_t i = 0; i < info->type_count; i++)
    {
        const dbg_type *t = &info->types[i];

        if(!t->name || (strcmp(t->name, name) && strcmp(t->qualified_name, name))) continue;
        if(!t->declaration) return (uint32_t)i;
        if(declared == DBG_NONE) declared = (uint32_t)i;
    }

    return declared;
}

uint32_t dbg_type_strip(const dbg_info *info, uint32_t type)
{
    for(int n = 0; n < MAX_NEST && type != DBG_NONE; n++)
    {
        switch(info->types[type].kind)
        {
            case DBG_TYPE_TYPEDEF:
            case DBG_TYPE_CONST:
            case DBG_TYPE_VOLATILE:
            case DBG_TYPE_RESTRICT:
            case DBG_TYPE_ATOMIC:
                type = info->types[type].target;
                break;
            default:
                return type;
        }
    }

    return type;
}

// ----- Writing types

typedef struct
{
    char  *out;
    size_t size;
    size_t length;  ///< What the text needs, which may be more than fits.
} text;

/** Writing a declarator goes from the outside in, so each step puts its part around the inner text. */
static void put(text *t, const char *s)
{
    size_t n = strlen(s);

    if(t->size && t->length < t->size - 1)
    {
        size_t room = t->size - 1 - t->length;

        memcpy(t->out + t->length, s, n < room ? n : room);
        t->out[t->length + (n < room ? n : room)] = 0;
    }

    t->length += n;
}

static void write_type(const dbg_info *info, uint32_t type, const char *inner, text *t, int nest);

/** The type's own name, with struct, union or enum before it in C. */
static void write_name(const dbg_info *info, const dbg_type *type, text *t)
{
    static const char *const tags[] = {[DBG_TYPE_ENUMERATION] = "enum ",
                                       [DBG_TYPE_STRUCTURE]   = "struct ",
                                       [DBG_TYPE_UNION]       = "union ",
                                       [DBG_TYPE_CLASS]       = "class "};

    (void)info;

    if(!type->cxx && type->kind >= DBG_TYPE_ENUMERATION && type->kind <= DBG_TYPE_CLASS) put(t, tags[type->kind]);

    put(t, type->qualified_name ? type->qualified_name : type->name ? type->name : "(anonymous)");
}

static void write_with_inner(const dbg_info *info, uint32_t type, const char *prefix, const char *inner,
                             const char *suffix, text *t, int nest)
{
    size_t length = strlen(prefix) + strlen(inner) + strlen(suffix);
    char  *joined = malloc(length + 1);

    if(!joined) return;

    strcpy(joined, prefix);
    strcat(joined, inner);
    strcat(joined, suffix);
    write_type(info, type, joined, t, nest + 1);
    free(joined);
}

static void write_type(const dbg_info *info, uint32_t type, const char *inner, text *t, int nest)
{
    if(nest > MAX_NEST)
    {
        put(t, "...");
        return;
    }

    if(type == DBG_NONE)
    {
        put(t, "void");

        if(*inner)
        {
            put(t, " ");
            put(t, inner);
        }

        return;
    }

    const dbg_type *ty = &info->types[type];

    switch(ty->kind)
    {
        case DBG_TYPE_CONST:
        case DBG_TYPE_VOLATILE:
        case DBG_TYPE_RESTRICT:
        case DBG_TYPE_ATOMIC:
        {
            const char   *word   = ty->kind == DBG_TYPE_CONST      ? "const"
                                   : ty->kind == DBG_TYPE_VOLATILE ? "volatile"
                                   : ty->kind == DBG_TYPE_RESTRICT ? "restrict"
                                                                   : "_Atomic";
            uint32_t      target = ty->target;
            dbg_type_kind under  = target != DBG_NONE ? info->types[target].kind : DBG_TYPE_BASE;

            // A qualified pointer: the word goes after its star, "char *const p".
            if(under == DBG_TYPE_POINTER || under == DBG_TYPE_REFERENCE || under == DBG_TYPE_RVALUE_REFERENCE ||
               under == DBG_TYPE_POINTER_TO_MEMBER)
            {
                write_with_inner(info, target, word, *inner ? " " : "", inner, t, nest);
                return;
            }

            put(t, word);
            put(t, " ");
            write_type(info, target, inner, t, nest + 1);
            return;
        }
        case DBG_TYPE_POINTER:
        case DBG_TYPE_REFERENCE:
        case DBG_TYPE_RVALUE_REFERENCE:
        case DBG_TYPE_POINTER_TO_MEMBER:
        {
            char star[PEFILE_NAME_MAX * 4] = "";

            if(ty->kind == DBG_TYPE_POINTER_TO_MEMBER)
            {
                const dbg_member *m = ty->member_count ? &info->members[ty->first_member] : NULL;
                const dbg_type   *c = m && m->type != DBG_NONE ? &info->types[m->type] : NULL;

                snprintf(star, sizeof(star), "%s::*", c && c->qualified_name ? c->qualified_name : "");
            }
            else
                strcpy(star, ty->kind == DBG_TYPE_POINTER ? "*" : ty->kind == DBG_TYPE_REFERENCE ? "&" : "&&");

            dbg_type_kind under = ty->target != DBG_NONE ? info->types[ty->target].kind : DBG_TYPE_BASE;

            // A pointer to an array or a function is bracketed: "int (*)[4]", "int (*)(int)".
            if(under == DBG_TYPE_ARRAY || under == DBG_TYPE_FUNCTION)
            {
                size_t length = strlen(star) + strlen(inner) + 3;
                char  *joined = malloc(length + 1);

                if(!joined) return;

                snprintf(joined, length + 1, "(%s%s)", star, inner);
                write_type(info, ty->target, joined, t, nest + 1);
                free(joined);
                return;
            }

            write_with_inner(info, ty->target, star, inner, "", t, nest);
            return;
        }
        case DBG_TYPE_ARRAY:
        {
            char dims[256] = "";

            for(uint32_t i = 0; i < ty->member_count; i++)
            {
                const dbg_member *m = &info->members[ty->first_member + i];
                char              one[32];

                if(m->kind != DBG_MEMBER_DIMENSION) continue;

                if(m->value >= 0)
                    snprintf(one, sizeof(one), "[%lld]", (long long)m->value);
                else
                    strcpy(one, "[]");

                if(strlen(dims) + strlen(one) < sizeof(dims)) strcat(dims, one);
            }

            write_with_inner(info, ty->target, "", inner, dims, t, nest);
            return;
        }
        case DBG_TYPE_FUNCTION:
        {
            text params = {NULL, 0, 0};
            char list[512];

            params.out  = list;
            params.size = sizeof(list);
            list[0]     = 0;
            put(&params, "(");

            bool first = true;

            for(uint32_t i = 0; i < ty->member_count; i++)
            {
                const dbg_member *m = &info->members[ty->first_member + i];

                if(m->kind != DBG_MEMBER_PARAMETER && m->kind != DBG_MEMBER_VARIADIC) continue;
                if(!first) put(&params, ", ");

                first = false;

                if(m->kind == DBG_MEMBER_VARIADIC)
                    put(&params, "...");
                else
                    write_type(info, m->type, "", &params, nest + 1);
            }

            if(first && !ty->cxx) put(&params, "void");

            put(&params, ")");
            write_with_inner(info, ty->target, "", inner, list, t, nest);
            return;
        }
        default:
            write_name(info, ty, t);

            if(*inner)
            {
                put(t, " ");
                put(t, inner);
            }

            return;
    }
}

size_t dbg_type_text(const dbg_info *info, uint32_t type, const char *name, char *out, size_t size)
{
    text t = {out, size, 0};

    if(size) out[0] = 0;

    write_type(info, type, name ? name : "", &t, 0);

    return t.length;
}