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
 * @file expr.c
 * @brief C and C++ expressions over the debugged program, evaluated in the types of its debugging information.
 *
 * A recursive descent parser that evaluates as it parses: each step gives a value, which is an object somewhere (in
 * memory, in a register, at a location of DWARF's in pieces) or bytes of its own, with its type. A type is one of the
 * model's, of the image it came from, or one of C's own for numbers and registers; a pointer to a type or a part of an
 * array that the model has no type for is the type with pointers added or dimensions indexed. The right operand of
 * && and || that is not needed is parsed without being evaluated.
 */

#include "expr.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "demangle.h"
#include "dwexpr.h"

#define NAME_SIZE      256
#define VALUE_BYTES    64     ///< The most bytes of a value not in memory: a structure in registers.
#define OBJECT_MAX     65536  ///< The most bytes of an object read to show it.
#define ELEMENTS_MAX   100    ///< Elements of an array shown.
#define STRING_MAX     200    ///< Characters of a string shown.
#define NEST_MAX       8      ///< Structures shown inside structures.
#define TYPE_TEXT_SIZE 256

// ----- Text that grows

typedef struct
{
    char  *text;
    size_t length;
    size_t size;
    bool   full;  ///< Out of memory, or past what is shown.
} sbuf;

static void sb_put(sbuf *b, const char *s, size_t n)
{
    if(b->full) return;

    if(b->length + n + 1 > b->size)
    {
        size_t size = b->size ? b->size * 2 : 256;

        while(size < b->length + n + 1) size *= 2;

        if(size > 1024 * 1024)
        {
            b->full = true;
            return;
        }

        char *grown = realloc(b->text, size);

        if(!grown)
        {
            b->full = true;
            return;
        }

        b->text = grown;
        b->size = size;
    }

    memcpy(b->text + b->length, s, n);
    b->length += n;
    b->text[b->length] = 0;
}

static void sb_str(sbuf *b, const char *s) { sb_put(b, s, strlen(s)); }

static void sb_printf(sbuf *b, const char *format, ...)
{
    char    line[512];
    va_list args;

    va_start(args, format);
    int n = vsnprintf(line, sizeof(line), format, args);
    va_end(args);

    if(n > 0) sb_put(b, line, (size_t)n < sizeof(line) ? (size_t)n : sizeof(line) - 1);
}

static const char *sb_text(const sbuf *b) { return b->text ? b->text : ""; }

// ----- Types

/** C's own types, for numbers, registers and the casts the model has no type for. */
typedef enum
{
    BT_NONE,  ///< The type is the model's.
    BT_VOID,
    BT_BOOL,
    BT_CXX_BOOL,  ///< C++'s bool: what its comparisons and logical operators give.
    BT_CHAR,
    BT_SCHAR,
    BT_UCHAR,
    BT_SHORT,
    BT_USHORT,
    BT_INT,
    BT_UINT,
    BT_LONG,
    BT_ULONG,
    BT_LLONG,
    BT_ULLONG,
    BT_FLOAT,
    BT_DOUBLE,
    BT_LDOUBLE,
    BT_CODE,  ///< void (*)(void): RIP, a function, an export.
    BT_DATA,  ///< void *: RSP, RBP.
} builtin;

typedef enum
{
    C_UNKNOWN,
    C_VOID,
    C_INT,
    C_BOOL,
    C_FLOAT,
    C_ENUM,
    C_POINTER,
    C_ARRAY,
    C_RECORD,
    C_FUNCTION,
    C_REFERENCE,
} tclass;

static const struct
{
    const char *name;
    uint8_t     size;
    uint8_t     cls;
    bool        is_signed;
    bool        is_char;
} builtins[] = {
    [BT_NONE]     = {                 "?",  0, C_UNKNOWN, false, false},
    [BT_VOID]     = {              "void",  0,    C_VOID, false, false},
    [BT_BOOL]     = {             "_Bool",  1,    C_BOOL, false, false},
    [BT_CXX_BOOL] = {              "bool",  1,    C_BOOL, false, false},
    [BT_CHAR]     = {              "char",  1,     C_INT,  true,  true},
    [BT_SCHAR]    = {       "signed char",  1,     C_INT,  true,  true},
    [BT_UCHAR]    = {     "unsigned char",  1,     C_INT, false,  true},
    [BT_SHORT]    = {             "short",  2,     C_INT,  true, false},
    [BT_USHORT]   = {    "unsigned short",  2,     C_INT, false, false},
    [BT_INT]      = {               "int",  4,     C_INT,  true, false},
    [BT_UINT]     = {      "unsigned int",  4,     C_INT, false, false},
    [BT_LONG]     = {              "long",  4,     C_INT,  true, false},
    [BT_ULONG]    = {     "unsigned long",  4,     C_INT, false, false},
    [BT_LLONG]    = {         "long long",  8,     C_INT,  true, false},
    [BT_ULLONG]   = {"unsigned long long",  8,     C_INT, false, false},
    [BT_FLOAT]    = {             "float",  4,   C_FLOAT,  true, false},
    [BT_DOUBLE]   = {            "double",  8,   C_FLOAT,  true, false},
    [BT_LDOUBLE]  = {       "long double", 16,   C_FLOAT,  true, false},
    [BT_CODE]     = {    "void (*)(void)",  8, C_POINTER, false, false},
    [BT_DATA]     = {            "void *",  8, C_POINTER, false, false},
};

/** A type: the model's, of an image, or C's own; with pointers to it added, or dimensions of an array indexed. */
typedef struct
{
    const src_image *image;  ///< NULL for C's own.
    uint32_t         type;   ///< In image's types; DBG_NONE for void.
    uint8_t          bt;     ///< When image is NULL.
    uint8_t          pointers;
    uint8_t          dims;  ///< An array's dimensions already indexed: it is an array of the ones left.
} xtype;

static xtype bt_type(builtin bt) { return (xtype){.image = NULL, .type = DBG_NONE, .bt = (uint8_t)bt}; }

static const dbg_type *model(const xtype *t)
{
    if(!t->image || t->type == DBG_NONE) return NULL;

    return &t->image->info.types[t->type];
}

/** The type without its typedefs and qualifiers. */
static xtype strip(xtype t)
{
    if(t.image && !t.pointers && t.type != DBG_NONE) t.type = dbg_type_strip(&t.image->info, t.type);

    return t;
}

static uint32_t dimension_count(const xtype *t)
{
    const dbg_type *m = model(t);

    if(!m || m->kind != DBG_TYPE_ARRAY) return 0;

    uint32_t n = 0;

    for(uint32_t i = 0; i < m->member_count; i++)
        if(t->image->info.members[m->first_member + i].kind == DBG_MEMBER_DIMENSION) n++;

    return n;
}

static int64_t dimension(const xtype *t, uint32_t which)
{
    const dbg_type *m = model(t);
    uint32_t        n = 0;

    for(uint32_t i = 0; i < m->member_count; i++)
    {
        const dbg_member *member = &t->image->info.members[m->first_member + i];

        if(member->kind == DBG_MEMBER_DIMENSION && n++ == which) return member->value;
    }

    return 0;
}

static tclass classify(xtype t)
{
    if(t.pointers) return C_POINTER;
    if(!t.image) return (tclass)builtins[t.bt].cls;

    t = strip(t);

    const dbg_type *m = model(&t);

    if(!m) return C_VOID;

    switch(m->kind)
    {
        case DBG_TYPE_BASE:
            if(m->encoding == DW_ATE_float) return C_FLOAT;
            if(m->encoding == DW_ATE_boolean) return C_BOOL;
            return C_INT;
        case DBG_TYPE_UNSPECIFIED:
            return m->size ? C_POINTER : C_VOID;
        case DBG_TYPE_POINTER:
            return C_POINTER;
        case DBG_TYPE_POINTER_TO_MEMBER:
            return C_INT;
        case DBG_TYPE_REFERENCE:
        case DBG_TYPE_RVALUE_REFERENCE:
            return C_REFERENCE;
        case DBG_TYPE_ARRAY:
            return C_ARRAY;
        case DBG_TYPE_ENUMERATION:
            return C_ENUM;
        case DBG_TYPE_STRUCTURE:
        case DBG_TYPE_UNION:
        case DBG_TYPE_CLASS:
            return C_RECORD;
        case DBG_TYPE_FUNCTION:
            return C_FUNCTION;
        default:
            return C_UNKNOWN;
    }
}

static uint64_t type_size(xtype t);

/** What a pointer or a reference points to, or an array's element (or the array of its dimensions left). */
static xtype target(xtype t)
{
    if(t.pointers)
    {
        t.pointers--;
        return t;
    }

    if(!t.image) return bt_type(BT_VOID);

    t = strip(t);

    const dbg_type *m = model(&t);

    if(m && m->kind == DBG_TYPE_ARRAY && t.dims + 1u < dimension_count(&t))
    {
        t.dims++;
        return t;
    }

    return (xtype){.image = t.image, .type = m ? m->target : DBG_NONE};
}

static uint64_t type_size(xtype t)
{
    if(t.pointers) return 8;
    if(!t.image) return builtins[t.bt].size;

    xtype           s = strip(t);
    const dbg_type *m = model(&s);

    if(!m) return 0;

    switch(m->kind)
    {
        case DBG_TYPE_POINTER:
        case DBG_TYPE_REFERENCE:
        case DBG_TYPE_RVALUE_REFERENCE:
            return m->size ? m->size : 8;
        case DBG_TYPE_ARRAY:
        {
            uint32_t n     = dimension_count(&s);
            uint64_t count = 1;

            if(!s.dims && m->size) return m->size;

            for(uint32_t i = s.dims; i < n; i++)
            {
                int64_t d = dimension(&s, i);

                count *= d > 0 ? (uint64_t)d : 0;
            }

            return count * type_size((xtype){.image = s.image, .type = m->target});
        }
        default:
            return m->size;
    }
}

static bool is_signed(xtype t)
{
    if(t.pointers) return false;
    if(!t.image) return builtins[t.bt].is_signed;

    t = strip(t);

    const dbg_type *m = model(&t);

    if(!m) return false;

    if(m->kind == DBG_TYPE_ENUMERATION)
    {
        // An enumeration is signed when its underlying type is, or when one of its values is negative.
        if(m->target != DBG_NONE) return is_signed((xtype){.image = t.image, .type = m->target});

        for(uint32_t i = 0; i < m->member_count; i++)
            if(t.image->info.members[m->first_member + i].value < 0) return true;

        return false;
    }

    return m->encoding == DW_ATE_signed || m->encoding == DW_ATE_signed_char ||
           (m->encoding == DW_ATE_float && m->kind == DBG_TYPE_BASE);
}

/** Whether a type is one of C's characters, which are shown with their character. */
static bool is_char(xtype t)
{
    if(t.pointers) return false;
    if(!t.image) return builtins[t.bt].is_char;

    t = strip(t);

    const dbg_type *m = model(&t);

    return m && m->kind == DBG_TYPE_BASE && m->size == 1 &&
           (m->encoding == DW_ATE_signed_char || m->encoding == DW_ATE_unsigned_char || m->encoding == DW_ATE_UTF);
}

/** Whether a pointer's target is code: a function, or C's own code pointer. */
static bool points_to_code(xtype t)
{
    if(!t.image && !t.pointers) return t.bt == BT_CODE;

    return classify(target(t)) == C_FUNCTION;
}

static void type_text(xtype t, char *out, size_t size)
{
    if(!t.image)
    {
        snprintf(out, size, "%s", builtins[t.bt].name);

        for(unsigned i = 0; i < t.pointers; i++)
            snprintf(out + strlen(out), size - strlen(out), "%s", out[strlen(out) - 1] == '*' ? "*" : " *");

        return;
    }

    if(t.dims)
    {
        // The element's type, then the dimensions left.
        xtype           s = strip((xtype){.image = t.image, .type = t.type});
        const dbg_type *m = model(&s);

        dbg_type_text(&t.image->info, m->target, NULL, out, size);

        if(t.pointers) snprintf(out + strlen(out), size - strlen(out), " (*)");

        snprintf(out + strlen(out), size - strlen(out), " ");

        for(uint32_t i = t.dims; i < dimension_count(&s); i++)
            snprintf(out + strlen(out), size - strlen(out), "[%lld]", (long long)dimension(&s, i));

        return;
    }

    if(t.type == DBG_NONE)
        snprintf(out, size, "void");
    else
        dbg_type_text(&t.image->info, t.type, NULL, out, size);

    for(unsigned i = 0; i < t.pointers; i++)
    {
        size_t n = strlen(out);

        snprintf(out + n, size - n, "%s", n && out[n - 1] == '*' ? "*" : " *");
    }
}

// ----- Values

typedef enum
{
    V_BYTES,     ///< Its own bytes: a number, a result, a part of an object not in memory.
    V_MEMORY,    ///< An object in memory, a bit field when bit_size is not 0.
    V_LOCATION,  ///< An object at a DWARF location that is not simply memory: registers, pieces.
    V_REGISTER,  ///< A register of the frame, by its DWARF number.
} vkind;

typedef struct
{
    xtype    type;
    xtype    shown;  ///< The reference type it came through, shown instead of type; shown.image NULL and bt 0: none.
    bool     has_shown;
    vkind    kind;
    uint64_t address;
    uint16_t bit_offset;  ///< A bit field's first bit from address.
    uint16_t bit_size;
    unsigned reg;
    dwloc    loc;
    uint8_t  bytes[VALUE_BYTES];
} value;

typedef struct
{
    const dbg_expr_env *env;
    const char         *start;
    const char         *p;
    char               *error;
    size_t              error_size;
    bool                failed;
    int                 skip;  ///< Parsing without evaluating: the right of && or || that is not needed.
    bool                allow_assign;
    bool                cxx;  ///< In C++: comparisons and logical operators give bool, not int.

    // The frame: its image, function and address as linked.
    const src_image    *image;
    const dbg_function *function;
    uint64_t            linked;
} parser;

static bool fail(parser *ps, const char *format, ...)
{
    if(ps->failed || ps->skip) return false;

    ps->failed = true;

    if(ps->error && ps->error_size)
    {
        va_list args;

        va_start(args, format);
        vsnprintf(ps->error, ps->error_size, format, args);
        va_end(args);
    }

    return false;
}

static void value_bytes(value *v, xtype type, const void *bytes, size_t size)
{
    memset(v, 0, sizeof(*v));
    v->type = type;
    v->kind = V_BYTES;

    if(size > VALUE_BYTES) size = VALUE_BYTES;

    memcpy(v->bytes, bytes, size);
}

static void value_number(value *v, builtin bt, uint64_t number) { value_bytes(v, bt_type(bt), &number, 8); }

/** A comparison's result, 1 or 0, from the order of its operands (-1, 0, 1); -1 when @p op is not a comparison. */
static int relation(const char *op, int compare)
{
    if(!strcmp(op, "==")) return compare == 0;
    if(!strcmp(op, "!=")) return compare != 0;
    if(!strcmp(op, "<")) return compare < 0;
    if(!strcmp(op, ">")) return compare > 0;
    if(!strcmp(op, "<=")) return compare <= 0;
    if(!strcmp(op, ">=")) return compare >= 0;
    return -1;
}

/** What a comparison, !, && or || gives: bool in C++, int in C. */
static void value_truth(const parser *ps, value *v, bool truth)
{ value_number(v, ps->cxx ? BT_CXX_BOOL : BT_INT, truth); }

// ----- The program, through the env

static bool read_memory(parser *ps, uint64_t address, void *buffer, size_t size)
{
    if(!size) return true;

    return ps->env->read_memory && ps->env->read_memory(ps->env->user, address, buffer, size);
}

static bool expr_read_memory(void *user, uint64_t address, void *buffer, size_t size)
{ return read_memory(user, address, buffer, size); }

static bool expr_write_memory(void *user, uint64_t address, const void *buffer, size_t size)
{
    parser *ps = user;

    return ps->env->write_memory && ps->env->write_memory(ps->env->user, address, buffer, size);
}

static bool expr_read_register(void *user, unsigned reg, void *buffer, size_t size)
{
    parser *ps = user;

    if(!ps->env->frame || reg >= CFI_REGS || !(ps->env->frame->regs.known & 1ull << reg) || size > 16) return false;

    memcpy(buffer, ps->env->frame->regs.value[reg], size);
    return true;
}

static bool expr_write_register(void *user, unsigned reg, const void *buffer, size_t size)
{
    parser  *ps    = user;
    uint64_t value = 0;

    if(!ps->env->frame || !ps->env->write_register || reg > DW_X86_RA || size > 8) return false;

    if(reg < DW_X86_RA) memcpy(&value, ps->env->frame->regs.value[reg], 8);

    memcpy(&value, buffer, size);

    if(!ps->env->write_register(ps->env->user, reg, value)) return false;

    cfi_regs_set(&ps->env->frame->regs, reg, value);
    return true;
}

static const dw_unit *unit_of(const src_image *image, uint32_t unit)
{ return unit < image->info.dw.unit_count ? &image->info.dw.units[unit] : NULL; }

static bool expr_call_frame_cfa(void *user, uint64_t *value)
{
    parser *ps = user;

    return ps->env->frame && ps->env->unwinder && cfi_frame_cfa(ps->env->unwinder, ps->env->frame, value) == CFI_OK;
}

/** The expression of a location at the frame's address: its own, or the one of its list that holds there. */
static bool location_expression(parser *ps, const src_image *image, const dbg_location *location, const uint8_t **expr,
                                size_t *size)
{
    if(location->kind == DBG_LOCATION_EXPRESSION)
    {
        *expr = location->expression;
        *size = location->size;
        return true;
    }

    const dw_unit *unit = unit_of(image, location->unit);

    return location->kind == DBG_LOCATION_LIST && unit && ps->env->frame &&
           dwarf_location_at(&image->info.dw, unit, location->list, ps->linked, expr, size);
}

typedef struct
{
    parser          *ps;
    const src_image *image;
    uint32_t         unit;
} expr_user;

static bool expr_frame_base(void *user, uint64_t *value);

static bool expr_debug_addr(void *user, uint64_t index, uint64_t *value)
{
    expr_user     *u    = user;
    const dw_unit *unit = unit_of(u->image, u->unit);

    return unit && dwarf_address(&u->image->info.dw, unit, index, value);
}

static bool user_read_memory(void *user, uint64_t address, void *buffer, size_t size)
{ return expr_read_memory(((expr_user *)user)->ps, address, buffer, size); }

static bool user_write_memory(void *user, uint64_t address, const void *buffer, size_t size)
{ return expr_write_memory(((expr_user *)user)->ps, address, buffer, size); }

static bool user_read_register(void *user, unsigned reg, void *buffer, size_t size)
{ return expr_read_register(((expr_user *)user)->ps, reg, buffer, size); }

static bool user_write_register(void *user, unsigned reg, const void *buffer, size_t size)
{ return expr_write_register(((expr_user *)user)->ps, reg, buffer, size); }

static bool user_call_frame_cfa(void *user, uint64_t *value)
{ return expr_call_frame_cfa(((expr_user *)user)->ps, value); }

/** A context for DWARF's expressions of a unit of an image, in the parser's frame. */
static void dwarf_context(expr_user *u, dwexpr_context *ctx)
{
    const dw_unit *unit = unit_of(u->image, u->unit);

    memset(ctx, 0, sizeof(*ctx));
    ctx->user           = u;
    ctx->address_size   = unit ? unit->address_size : 8;
    ctx->offset_size    = unit && unit->is64 ? 8 : 4;
    ctx->version        = unit ? (uint8_t)unit->version : 5;
    ctx->bias           = u->image->bias;
    ctx->read_memory    = user_read_memory;
    ctx->write_memory   = user_write_memory;
    ctx->read_register  = user_read_register;
    ctx->write_register = user_write_register;
    ctx->frame_base     = expr_frame_base;
    ctx->call_frame_cfa = user_call_frame_cfa;
    ctx->debug_addr     = expr_debug_addr;
}

static bool expr_frame_base(void *user, uint64_t *value)
{
    expr_user *u  = user;
    parser    *ps = u->ps;

    if(!ps->function || ps->image != u->image) return false;

    const uint8_t *expr;
    size_t         size;

    if(!location_expression(ps, u->image, &ps->function->frame_base, &expr, &size)) return false;

    expr_user      base = {ps, u->image, ps->function->frame_base.unit};
    dwexpr_context ctx;

    dwarf_context(&base, &ctx);
    return dwexpr_frame_base(&ctx, expr, size, value) == DWEXPR_OK;
}

/** Reads @p size bytes of an object at a location. */
static bool read_location(parser *ps, const src_image *image, uint32_t unit, const dwloc *loc, void *buffer,
                          size_t size)
{
    expr_user      u = {ps, image, unit};
    dwexpr_context ctx;

    dwarf_context(&u, &ctx);
    return dwloc_read(&ctx, loc, buffer, size) == DWEXPR_OK;
}

// ----- Reading and writing values

/** Takes a reference's object in its place, keeping the reference's type to show. */
static bool dereference_reference(parser *ps, value *v);

static bool read_value(parser *ps, const value *v, void *buffer, size_t size)
{
    memset(buffer, 0, size);

    switch(v->kind)
    {
        case V_BYTES:
            memcpy(buffer, v->bytes, size < VALUE_BYTES ? size : VALUE_BYTES);
            return true;
        case V_REGISTER:
            if(!expr_read_register(ps, v->reg, buffer, size > 8 ? 8 : size))
                return fail(ps, "The register is not known in this frame");
            return true;
        case V_LOCATION:
            // The image and unit were used when the location was evaluated; reading needs only memory and registers.
            if(!read_location(ps, ps->image ? ps->image : &ps->env->session->images[0], 0, &v->loc, buffer, size))
                return fail(ps, "The value cannot be read");
            return true;
        case V_MEMORY:
            break;
    }

    if(!v->bit_size)
    {
        if(!read_memory(ps, v->address, buffer, size))
            return fail(ps, "Cannot read memory at 0x%016llX", (unsigned long long)v->address);

        return true;
    }

    // A bit field: the bytes that hold it, then its bits, sign extended for a signed type.
    uint8_t  raw[16] = {0};
    unsigned bytes   = (v->bit_offset + v->bit_size + 7) / 8;

    if(bytes > sizeof(raw) || !read_memory(ps, v->address, raw, bytes))
        return fail(ps, "Cannot read memory at 0x%016llX", (unsigned long long)v->address);

    uint64_t bits = 0;

    for(unsigned i = 0; i < v->bit_size; i++)
    {
        unsigned at = v->bit_offset + i;

        if(raw[at / 8] >> (at % 8) & 1) bits |= 1ull << i;
    }

    if(is_signed(v->type) && v->bit_size < 64 && bits >> (v->bit_size - 1) & 1) bits |= ~0ull << v->bit_size;

    memcpy(buffer, &bits, size < 8 ? size : 8);
    return true;
}

static bool write_value(parser *ps, const value *v, const void *buffer, size_t size)
{
    switch(v->kind)
    {
        case V_BYTES:
            return fail(ps, "The expression is not an object that can be set");
        case V_REGISTER:
            if(!expr_write_register(ps, v->reg, buffer, size)) return fail(ps, "The register cannot be set here");
            return true;
        case V_LOCATION:
        {
            expr_user      u = {ps, ps->image ? ps->image : &ps->env->session->images[0], 0};
            dwexpr_context ctx;

            dwarf_context(&u, &ctx);

            if(dwloc_write(&ctx, &v->loc, buffer, size) != DWEXPR_OK) return fail(ps, "The value cannot be set");

            return true;
        }
        case V_MEMORY:
            break;
    }

    if(!v->bit_size)
    {
        if(!expr_write_memory(ps, v->address, buffer, size))
            return fail(ps, "Cannot write memory at 0x%016llX", (unsigned long long)v->address);

        return true;
    }

    uint8_t  raw[16] = {0};
    unsigned bytes   = (v->bit_offset + v->bit_size + 7) / 8;
    uint64_t bits    = 0;

    memcpy(&bits, buffer, size < 8 ? size : 8);

    if(bytes > sizeof(raw) || !read_memory(ps, v->address, raw, bytes))
        return fail(ps, "Cannot read memory at 0x%016llX", (unsigned long long)v->address);

    for(unsigned i = 0; i < v->bit_size; i++)
    {
        unsigned at = v->bit_offset + i;

        raw[at / 8] = (uint8_t)((raw[at / 8] & ~(1u << at % 8)) | (unsigned)(bits >> i & 1) << at % 8);
    }

    if(!expr_write_memory(ps, v->address, raw, bytes))
        return fail(ps, "Cannot write memory at 0x%016llX", (unsigned long long)v->address);

    return true;
}

typedef enum
{
    S_INT,
    S_UINT,
    S_FLOAT,
} scalar_kind;

typedef struct
{
    scalar_kind kind;
    uint8_t     size;  ///< Of an integer after C's promotions: 4 or 8.
    int64_t     i;
    uint64_t    u;
    double      d;
} scalar;

/** An x87 extended value, the 10 bytes of a long double, as a double. */
static double extended_to_double(const uint8_t *bytes)
{
    uint64_t mantissa;
    uint16_t top;

    memcpy(&mantissa, bytes, 8);
    memcpy(&top, bytes + 8, 2);

    int    exponent = top & 0x7FFF;
    double sign     = top & 0x8000 ? -1.0 : 1.0;

    if(!exponent && !mantissa) return sign * 0.0;
    if(exponent == 0x7FFF) return mantissa << 1 ? NAN : sign * INFINITY;

    return sign * ldexp((double)mantissa, exponent - 16383 - 63);
}

static void double_to_extended(double d, uint8_t *bytes)
{
    memset(bytes, 0, 16);

    if(d == 0) return;

    int      exponent;
    double   fraction = frexp(fabs(d), &exponent);  // fraction in [0.5, 1)
    uint64_t mantissa = (uint64_t)ldexp(fraction, 64);
    uint16_t top      = (uint16_t)((exponent - 1 + 16383) | (d < 0 ? 0x8000 : 0));

    memcpy(bytes, &mantissa, 8);
    memcpy(bytes + 8, &top, 2);
}

static scalar make_int(int64_t i, uint8_t size, bool is_unsigned)
{
    scalar s = {.kind = is_unsigned ? S_UINT : S_INT, .size = size, .i = i, .u = (uint64_t)i, .d = 0};

    if(size == 4)
    {
        s.u = is_unsigned ? (uint32_t)s.u : (uint64_t)(int64_t)(int32_t)s.u;
        s.i = (int64_t)s.u;
    }

    s.d = is_unsigned ? (double)s.u : (double)s.i;
    return s;
}

static scalar make_float(double d)
{ return (scalar){.kind = S_FLOAT, .size = 8, .i = (int64_t)d, .u = (uint64_t)d, .d = d}; }

/** A value as a number, for arithmetic: integers promoted as C promotes them, arrays and functions as addresses. */
static bool to_scalar(parser *ps, const value *v, scalar *s)
{
    tclass   cls  = classify(v->type);
    uint64_t size = type_size(v->type);

    if(cls == C_ARRAY || cls == C_FUNCTION)
    {
        if(v->kind != V_MEMORY) return fail(ps, "The array is not in memory");

        *s = make_int((int64_t)v->address, 8, true);
        return true;
    }

    if(cls == C_FLOAT)
    {
        uint8_t raw[16];

        if(!read_value(ps, v, raw, size > 16 ? 16 : (size_t)size)) return false;

        float  f;
        double d;

        if(size == 4)
        {
            memcpy(&f, raw, 4);
            d = f;
        }
        else if(size == 8)
            memcpy(&d, raw, 8);
        else
            d = extended_to_double(raw);

        *s = make_float(d);
        return true;
    }

    if(cls != C_INT && cls != C_BOOL && cls != C_ENUM && cls != C_POINTER)
        return fail(ps, "The expression is not a number or a pointer");

    if(size > 8) return fail(ps, "Integers of %llu bytes are not supported", (unsigned long long)size);

    uint64_t raw = 0;

    if(!read_value(ps, v, &raw, (size_t)size)) return false;

    bool sign = is_signed(v->type) && cls != C_POINTER;

    if(sign && size < 8 && !v->bit_size && raw >> (size * 8 - 1) & 1) raw |= ~0ull << (size * 8);

    // C's promotions: smaller than int to int; int and larger keep their size and sign.
    if(size < 4)
        *s = make_int((int64_t)raw, 4, false);
    else
        *s = make_int((int64_t)raw, (uint8_t)size, !sign);

    return true;
}

/** Writes a number as an object of type @p type into @p out, as C converts it. */
static bool from_scalar(parser *ps, const scalar *s, xtype type, uint8_t *out, size_t *size)
{
    tclass   cls = classify(type);
    uint64_t n   = type_size(type);

    memset(out, 0, 16);
    *size = (size_t)n;

    if(cls == C_FLOAT)
    {
        double d = s->kind == S_FLOAT ? s->d : s->kind == S_UINT ? (double)s->u : (double)s->i;

        if(n == 4)
        {
            float f = (float)d;

            memcpy(out, &f, 4);
        }
        else if(n == 8)
            memcpy(out, &d, 8);
        else if(n == 16 || n == 10)
            double_to_extended(d, out);
        else
            return fail(ps, "Floating types of %llu bytes are not supported", (unsigned long long)n);

        return true;
    }

    if(cls == C_BOOL)
    {
        out[0] = s->kind == S_FLOAT ? s->d != 0 : s->u != 0;
        return true;
    }

    if(cls != C_INT && cls != C_ENUM && cls != C_POINTER) return fail(ps, "Cannot convert a number to that type");
    if(n > 8 || !n) return fail(ps, "Integers of %llu bytes are not supported", (unsigned long long)n);

    uint64_t bits = s->kind == S_FLOAT ? (is_signed(type) ? (uint64_t)(int64_t)s->d : (uint64_t)s->d) : s->u;

    memcpy(out, &bits, (size_t)n);
    return true;
}

static void value_scalar(value *v, const scalar *s)
{
    if(s->kind == S_FLOAT)
        value_bytes(v, bt_type(BT_DOUBLE), &s->d, 8);
    else if(s->size == 8)
        value_bytes(v, bt_type(s->kind == S_UINT ? BT_ULLONG : BT_LLONG), &s->u, 8);
    else
        value_bytes(v, bt_type(s->kind == S_UINT ? BT_UINT : BT_INT), &s->u, 4);
}

/** Makes a value its own bytes: an object at a location of pieces, before taking a part of it. */
static bool to_bytes(parser *ps, value *v)
{
    if(v->kind != V_LOCATION && v->kind != V_REGISTER) return true;

    uint64_t size = type_size(v->type);

    if(size > VALUE_BYTES) return fail(ps, "The object is too large to take outside memory");

    uint8_t bytes[VALUE_BYTES];

    if(!read_value(ps, v, bytes, (size_t)size)) return false;

    xtype type = v->type, shown = v->shown;
    bool  has = v->has_shown;

    value_bytes(v, type, bytes, (size_t)size);
    v->shown     = shown;
    v->has_shown = has;
    return true;
}

static bool dereference_reference(parser *ps, value *v)
{
    if(classify(v->type) != C_REFERENCE) return true;

    uint64_t address = 0;

    if(!read_value(ps, v, &address, 8)) return false;

    xtype reference = v->type;

    memset(v, 0, sizeof(*v));
    v->type      = target(reference);
    v->kind      = V_MEMORY;
    v->address   = address;
    v->shown     = reference;
    v->has_shown = true;
    return true;
}

// ----- Variables

static uint32_t scope_depth(const dbg_info *info, uint32_t scope)
{
    uint32_t depth = 0;

    for(; scope != DBG_NONE && depth < 64; scope = info->scopes[scope].parent) depth++;

    return depth;
}

static bool scope_holds(const dbg_info *info, uint32_t scope, uint64_t linked)
{
    const dbg_scope *s = &info->scopes[scope];

    for(uint32_t r = 0; r < s->range_count; r++)
    {
        const dbg_range *range = &info->ranges[s->first_range + r];

        if(linked >= range->low && linked < range->high) return true;
    }

    return false;
}

bool dbg_expr_in_scope(const dbg_info *info, const dbg_variable *variable, uint64_t linked)
{
    for(uint32_t scope = variable->scope, n = 0; scope != DBG_NONE && n < 64; scope = info->scopes[scope].parent, n++)
        if(!scope_holds(info, scope, linked)) return false;

    return true;
}

/** Reads a variable of an image into a value: its location evaluated in the frame. */
static bool load_variable(parser *ps, const src_image *image, const dbg_variable *variable, value *out)
{
    memset(out, 0, sizeof(*out));
    out->type = (xtype){.image = image, .type = variable->type};

    if(variable->address)
    {
        out->kind    = V_MEMORY;
        out->address = variable->address + image->bias;
        return dereference_reference(ps, out);
    }

    bool local = variable->kind == DBG_VARIABLE_ARGUMENT || variable->kind == DBG_VARIABLE_LOCAL;

    if(local && !ps->env->frame) return fail(ps, "\"%s\" needs a program stopped in its function", variable->name);
    if(variable->location.kind == DBG_LOCATION_NONE) return fail(ps, "\"%s\" is optimized out", variable->name);

    const uint8_t *expr;
    size_t         size;

    if(!location_expression(ps, image, &variable->location, &expr, &size))
        return fail(ps, "\"%s\" is not available here", variable->name);

    expr_user      u = {ps, image, variable->location.unit};
    dwexpr_context ctx;
    dwexpr_status  status;

    dwarf_context(&u, &ctx);
    status = dwexpr_evaluate(&ctx, expr, size, NULL, 0, &out->loc);

    if(status == DWEXPR_UNAVAILABLE) return fail(ps, "\"%s\" is not available here", variable->name);
    if(status != DWEXPR_OK) return fail(ps, "The location of \"%s\" cannot be found", variable->name);
    if(!out->loc.count || out->loc.pieces[0].kind == DWLOC_EMPTY)
        return fail(ps, "\"%s\" is optimized out", variable->name);

    const dwloc_piece *first = &out->loc.pieces[0];

    if(out->loc.count == 1 && !first->bit_size && first->kind == DWLOC_MEMORY)
    {
        out->kind    = V_MEMORY;
        out->address = first->value;
    }
    else if(out->loc.count == 1 && first->kind == DWLOC_UNAVAILABLE)
        return fail(ps, "\"%s\" is not available here", variable->name);
    else
        out->kind = V_LOCATION;

    return dereference_reference(ps, out);
}

// ----- Names

static bool name_is(const char *a, const char *b) { return a && !strcmp(a, b); }

/** The innermost local or argument named @p name seen in the frame's function. */
static const dbg_variable *find_local(const parser *ps, const char *name)
{
    if(!ps->function) return NULL;

    const dbg_info     *info  = &ps->image->info;
    uint32_t            index = dbg_function_index(info, ps->function);
    const dbg_variable *best  = NULL;
    uint32_t            depth = 0;

    for(size_t i = 0; i < info->variable_count; i++)
    {
        const dbg_variable *v = &info->variables[i];

        if(v->function != index || !name_is(v->name, name) || !dbg_expr_in_scope(info, v, ps->linked)) continue;

        uint32_t d = scope_depth(info, v->scope);

        if(!best || d > depth)
        {
            best  = v;
            depth = d;
        }
    }

    return best;
}

/** A member of a structure, union or class named @p name, in its bases and its unnamed members too. */
static bool find_member(xtype record, const char *name, uint64_t *offset, const dbg_member **found, xtype *type,
                        int nest)
{
    record = strip(record);

    const dbg_type *m = model(&record);

    if(!m || nest > NEST_MAX) return false;

    for(uint32_t i = 0; i < m->member_count; i++)
    {
        const dbg_member *member = &record.image->info.members[m->first_member + i];
        xtype             mt     = {.image = record.image, .type = member->type};

        if(member->kind == DBG_MEMBER_FIELD && name_is(member->name, name))
        {
            *offset = member->offset;
            *found  = member;
            *type   = mt;
            return true;
        }

        // A base, or an unnamed structure or union, holds its members at its offset; a virtual base's is not fixed.
        if((member->kind == DBG_MEMBER_BASE && !member->is_virtual) ||
           (member->kind == DBG_MEMBER_FIELD && !member->name && classify(mt) == C_RECORD))
        {
            uint64_t inner;

            if(find_member(mt, name, &inner, found, type, nest + 1))
            {
                *offset = member->offset + inner;
                return true;
            }
        }
    }

    return false;
}

/** The member @p name of the record @p v; false when it has none. */
static bool member_of(parser *ps, value *v, const char *name, bool quiet)
{
    if(classify(v->type) != C_RECORD) return quiet ? false : fail(ps, "The expression is not a structure or a union");

    uint64_t          offset;
    const dbg_member *member;
    xtype             type;

    if(!find_member(v->type, name, &offset, &member, &type, 0))
        return quiet ? false : fail(ps, "There is no member named %s", name);

    if(!to_bytes(ps, v)) return false;

    if(v->kind == V_BYTES)
    {
        uint64_t size = type_size(type);

        if(offset + size > VALUE_BYTES) return fail(ps, "The member is outside the value");

        uint8_t bytes[VALUE_BYTES] = {0};

        memcpy(bytes, v->bytes + offset, (size_t)size);

        if(member->bit_size)
        {
            unsigned first = member->bit_offset - (unsigned)member->offset * 8;
            uint64_t raw = 0, bits = 0;

            size_t have = VALUE_BYTES - (size_t)member->offset;

            memcpy(&raw, v->bytes + member->offset, have < 8 ? have : 8);

            bits = raw >> first & (member->bit_size < 64 ? (1ull << member->bit_size) - 1 : ~0ull);

            if(is_signed(type) && bits >> (member->bit_size - 1) & 1) bits |= ~0ull << member->bit_size;

            memcpy(bytes, &bits, 8);
        }

        value_bytes(v, type, bytes, VALUE_BYTES);
    }
    else
    {
        v->address += offset;
        v->type      = type;
        v->has_shown = false;

        if(member->bit_size)
        {
            v->bit_offset = (uint16_t)(member->bit_offset - member->offset * 8);
            v->bit_size   = member->bit_size;
        }
    }

    v->has_shown = false;
    return dereference_reference(ps, v);
}

static const char *const register_names[] = {"rax", "rdx", "rcx", "rbx", "rsi", "rdi", "rbp", "rsp", "r8",
                                             "r9",  "r10", "r11", "r12", "r13", "r14", "r15", "rip"};

/** A register by its name: its DWARF number, or -1. */
static int register_number(const char *name)
{
    for(int i = 0; i < (int)(sizeof(register_names) / sizeof(register_names[0])); i++)
    {
        const char *a = register_names[i], *b = name;

        while(*a && tolower((unsigned char)*b) == *a)
        {
            a++;
            b++;
        }

        if(!*a && !*b) return i;
    }

    return -1;
}

static bool load_register(parser *ps, int reg, value *out)
{
    if(!ps->env->frame) return fail(ps, "Registers need a program");

    memset(out, 0, sizeof(*out));
    out->kind = V_REGISTER;
    out->reg  = (unsigned)reg;
    out->type = bt_type(reg == DW_X86_RA ? BT_CODE : reg == DW_X86_RSP || reg == DW_X86_RBP ? BT_DATA : BT_LLONG);
    return true;
}

/** The text of a function's shown name before its parameters: "geo::point::length". */
static void function_name(const dbg_function *f, char *out, size_t size)
{
    const char *name = f->display_name ? f->display_name : f->name ? f->name : "";
    size_t      n    = strlen(name);

    snprintf(out, size, "%s", name);

    // From its end, the parenthesis that opens its parameters: after a const or a volatile, at depth 0.
    if(n && strchr(name, '('))
    {
        int depth = 0;

        for(size_t i = n; i-- > 0;)
        {
            if(name[i] == ')')
                depth++;
            else if(name[i] == '(' && !--depth)
            {
                if(i < size) out[i] = 0;
                break;
            }
        }
    }
}

/** The C++ name of a global or static: its linkage name demangled, else its name. */
static bool qualified_is(const dbg_variable *v, const char *name)
{
    if(!v->linkage_name) return name_is(v->name, name);

    char *demangled = dbg_demangle(v->linkage_name);
    bool  is        = demangled && !strcmp(demangled, name);

    free(demangled);
    return is;
}

/** A global or static of @p image named @p name; @p unit limits it to one unit's statics. */
static const dbg_variable *find_global(const src_image *image, const char *name, bool qualified, uint32_t unit,
                                       bool statics)
{
    const dbg_info *info = &image->info;

    for(size_t i = 0; i < info->variable_count; i++)
    {
        const dbg_variable *v = &info->variables[i];

        if(v->function != DBG_NONE) continue;
        if(statics ? v->kind != DBG_VARIABLE_STATIC : v->kind != DBG_VARIABLE_GLOBAL) continue;
        if(unit != DBG_NONE && v->unit != unit) continue;

        if(qualified ? qualified_is(v, name) : name_is(v->name, name)) return v;
    }

    return NULL;
}

/** Whether an enumeration is C++'s enum class, whose enumerators are named only with it. */
static bool is_enum_class(const dbg_info *info, const dbg_type *type)
{
    dw_unit *unit = dwarf_unit_at(&info->dw, type->die);
    dw_die   die;

    return type->cxx && unit && dwarf_die_at(&info->dw, unit, type->die, &die) &&
           dwarf_attr_uint(&info->dw, &die, DW_AT_enum_class, 0);
}

/** An enumerator named @p name (qualified with its enumeration or its scope when @p qualified). */
static bool find_enumerator(parser *ps, const char *name, bool qualified, value *out)
{
    const src_session *session = ps->env->session;
    const char        *last    = name;

    if(qualified)
        for(const char *s = strstr(name, "::"); s; s = strstr(s + 2, "::")) last = s + 2;

    for(size_t n = 0; n < session->count; n++)
    {
        const src_image *image = &session->images[n];
        const dbg_info  *info  = &image->info;

        for(size_t t = 0; t < info->type_count; t++)
        {
            const dbg_type *type = &info->types[t];

            if(type->kind != DBG_TYPE_ENUMERATION) continue;

            for(uint32_t i = 0; i < type->member_count; i++)
            {
                const dbg_member *member = &info->members[type->first_member + i];

                if(!name_is(member->name, last)) continue;
                if(!qualified && is_enum_class(info, type)) continue;

                if(qualified)
                {
                    // shapes::colour::red, or shapes::red for an enumeration's scope.
                    size_t      prefix = (size_t)(last - 2 - name);
                    const char *q      = type->qualified_name ? type->qualified_name : "";
                    const char *scope  = strrchr(q, ':');
                    size_t      parent = scope && scope > q ? (size_t)(scope - 1 - q) : 0;

                    bool by_type  = strlen(q) == prefix && !strncmp(q, name, prefix);
                    bool by_scope = parent == prefix && !strncmp(q, name, prefix) && !is_enum_class(info, type);

                    if(!by_type && !by_scope) continue;
                }

                xtype   et    = {.image = image, .type = (uint32_t)t};
                int64_t value = member->value;

                value_bytes(out, et, &value, 8);
                return true;
            }
        }
    }

    return false;
}

static bool lookup_global(parser *ps, const char *name, bool qualified, value *out)
{
    const src_session *session = ps->env->session;
    const src_image   *first   = ps->image;

    // The frame's image first, then the others.
    for(int pass = 0; pass < 2; pass++)
        for(size_t n = 0; n < session->count; n++)
        {
            const src_image *image = &session->images[n];

            if(first && (pass == 0) != (image == first)) continue;
            if(!first && pass) break;

            const dbg_variable *v = find_global(image, name, qualified, DBG_NONE, false);

            if(v) return load_variable(ps, image, v, out);
        }

    for(size_t n = 0; n < session->count; n++)
    {
        const dbg_variable *v = find_global(&session->images[n], name, qualified, DBG_NONE, true);

        if(v) return load_variable(ps, &session->images[n], v, out);
    }

    return false;
}

static bool lookup_code(parser *ps, const char *name, value *out)
{
    const src_session *session = ps->env->session;

    for(size_t n = 0; n < session->count; n++)
    {
        const src_image    *image = &session->images[n];
        const dbg_function *f     = dbg_function_named(&image->info, name);

        if(f)
        {
            value_number(out, BT_CODE, f->entry + image->bias);
            return true;
        }
    }

    for(size_t n = 0; n < session->count; n++)
    {
        const src_image *image = &session->images[n];

        for(size_t s = 0; s < image->info.symbol_count; s++)
            if(name_is(image->info.symbols[s].name, name))
            {
                value_number(out, BT_CODE, image->info.symbols[s].address + image->bias);
                return true;
            }
    }

    return false;
}

/** A name, as C and C++ look it up from the frame. */
static bool lookup(parser *ps, const char *name, bool qualified, bool global_only, value *out)
{
    if(!global_only && !qualified)
    {
        const dbg_variable *local = find_local(ps, name);

        if(local) return load_variable(ps, ps->image, local, out);

        // The members of this, in C++.
        const dbg_variable *self = find_local(ps, "this");

        if(self && strcmp(name, "this"))
        {
            value object;

            if(load_variable(ps, ps->image, self, &object) && classify(object.type) == C_POINTER)
            {
                uint64_t address = 0;

                if(read_value(ps, &object, &address, 8))
                {
                    value member;

                    memset(&member, 0, sizeof(member));
                    member.kind    = V_MEMORY;
                    member.address = address;
                    member.type    = target(object.type);

                    if(member_of(ps, &member, name, true))
                    {
                        *out = member;
                        return true;
                    }
                }
            }

            ps->failed = false;
        }
    }

    // The function's class and namespaces, in C++: geo::point::count, then geo::count.
    if(!global_only && ps->function && ps->function->linkage_name)
    {
        char scope[NAME_SIZE];

        function_name(ps->function, scope, sizeof(scope));

        for(;;)
        {
            char *colon = NULL;
            int   depth = 0;

            for(char *s = scope; *s; s++)
            {
                if(*s == '<')
                    depth++;
                else if(*s == '>')
                    depth--;
                else if(!depth && s[0] == ':' && s[1] == ':')
                    colon = s;
            }

            if(!colon) break;

            *colon = 0;

            char full[NAME_SIZE * 2];

            snprintf(full, sizeof(full), "%s::%s", scope, name);

            if(lookup_global(ps, full, true, out)) return true;
            if(ps->failed) return false;
        }
    }

    // The unit's statics, then the globals.
    if(!global_only && !qualified && ps->function)
    {
        const dbg_variable *v = find_global(ps->image, name, false, ps->function->unit, true);

        if(v) return load_variable(ps, ps->image, v, out);
    }

    if(lookup_global(ps, name, qualified, out)) return true;
    if(ps->failed) return false;
    if(lookup_code(ps, name, out)) return true;
    if(find_enumerator(ps, name, qualified, out)) return true;

    int reg = qualified || global_only ? -1 : register_number(name);

    if(reg >= 0) return load_register(ps, reg, out);

    return fail(ps, "No symbol \"%s\" in the current context", name);
}

// ----- Parsing

static void skip_spaces(parser *ps)
{
    while(*ps->p == ' ' || *ps->p == '\t') ps->p++;
}

/** Takes @p token when it is next and not the start of a longer operator in @p not_followed. */
static bool take(parser *ps, const char *token, const char *not_followed)
{
    size_t n = strlen(token);

    skip_spaces(ps);

    if(strncmp(ps->p, token, n)) return false;
    if(not_followed && ps->p[n] && strchr(not_followed, ps->p[n])) return false;

    ps->p += n;
    return true;
}

static bool is_name_start(char c) { return isalpha((unsigned char)c) || c == '_'; }

static bool is_name_char(char c) { return isalnum((unsigned char)c) || c == '_'; }

/** A name, with its scopes: a, a::b, ::a. Sets @p qualified when it has a ::, @p global when it starts with one. */
static bool read_name(parser *ps, char *out, size_t size, bool *qualified, bool *global)
{
    size_t n = 0;

    skip_spaces(ps);
    *qualified = false;
    *global    = false;

    if(ps->p[0] == ':' && ps->p[1] == ':')
    {
        *global = true;
        ps->p += 2;
    }

    if(!is_name_start(*ps->p)) return false;

    for(;;)
    {
        while(is_name_char(*ps->p))
        {
            if(n + 1 < size) out[n++] = *ps->p;
            ps->p++;
        }

        if(ps->p[0] == ':' && ps->p[1] == ':' && is_name_start(ps->p[2]))
        {
            *qualified = true;

            if(n + 2 < size)
            {
                out[n++] = ':';
                out[n++] = ':';
            }

            ps->p += 2;
            continue;
        }

        break;
    }

    out[n] = 0;
    return true;
}

static bool parse_expression(parser *ps, value *out);
static bool parse_unary(parser *ps, value *out);

/** A number as C writes it. */
static bool parse_number(parser *ps, value *out)
{
    const char *s = ps->p;
    char       *end;

    // Floating point: digits with a point or an exponent, not hexadecimal.
    bool is_float = false;

    if(!(s[0] == '0' && (s[1] == 'x' || s[1] == 'X')))
    {
        const char *q = s;

        while(isdigit((unsigned char)*q)) q++;

        is_float = *q == '.' || *q == 'e' || *q == 'E';
    }

    if(is_float)
    {
        double d = strtod(s, &end);
        bool   f = *end == 'f' || *end == 'F';

        if(f || *end == 'l' || *end == 'L') end++;

        ps->p = end;

        if(f)
        {
            float v = (float)d;

            value_bytes(out, bt_type(BT_FLOAT), &v, 4);
        }
        else
            value_bytes(out, bt_type(BT_DOUBLE), &d, 8);

        return true;
    }

    uint64_t n       = strtoull(s, &end, 0);
    bool     decimal = s[0] != '0' || end == s + 1;
    bool     is_u    = false;
    int      longs   = 0;

    for(;;)
    {
        if((*end == 'u' || *end == 'U') && !is_u)
            is_u = true;
        else if((*end == 'l' || *end == 'L') && longs < 2)
            longs++;
        else
            break;

        end++;
    }

    if(is_name_char(*end)) return fail(ps, "The number \"%.*s\" is not valid", (int)(end - s + 1), s);

    ps->p = end;

    // The first type that holds it, as C chooses: int, unsigned int (not for decimal), long long, unsigned long long.
    // long is int's size on DOS64.
    builtin bt;

    if(!is_u && longs < 2 && n <= 0x7FFFFFFF)
        bt = longs ? BT_LONG : BT_INT;
    else if((is_u || !decimal) && longs < 2 && n <= 0xFFFFFFFF)
        bt = longs ? BT_ULONG : BT_UINT;
    else if(!is_u && n <= 0x7FFFFFFFFFFFFFFFull)
        bt = BT_LLONG;
    else
        bt = BT_ULLONG;

    value_number(out, bt, n);
    return true;
}

static bool parse_char(parser *ps, value *out)
{
    const char *s = ps->p + 1;
    int         c;

    if(*s == '\\')
    {
        s++;

        switch(*s)
        {
            case 'n':
                c = '\n';
                s++;
                break;
            case 't':
                c = '\t';
                s++;
                break;
            case 'r':
                c = '\r';
                s++;
                break;
            case '0':
            case '1':
            case '2':
            case '3':
            case '4':
            case '5':
            case '6':
            case '7':
                c = 0;

                for(int i = 0; i < 3 && *s >= '0' && *s <= '7'; i++) c = c * 8 + *s++ - '0';

                break;
            case 'x':
                c = (int)strtol(s + 1, (char **)&s, 16);
                break;
            case 0:
                return fail(ps, "The character is not closed");
            default:
                c = (unsigned char)*s++;
                break;
        }
    }
    else if(*s && *s != '\'')
        c = (unsigned char)*s++;
    else
        return fail(ps, "The character is empty");

    if(*s != '\'') return fail(ps, "The character is not closed");

    ps->p = s + 1;
    value_number(out, BT_INT, (uint64_t)(int64_t)(signed char)c);
    return true;
}

static bool parse_primary(parser *ps, value *out)
{
    skip_spaces(ps);

    if(isdigit((unsigned char)*ps->p) || (*ps->p == '.' && isdigit((unsigned char)ps->p[1])))
        return parse_number(ps, out);

    if(*ps->p == '\'') return parse_char(ps, out);

    if(take(ps, "(", NULL))
    {
        if(!parse_expression(ps, out)) return false;
        if(!take(ps, ")", NULL)) return fail(ps, "A ) is missing");

        return true;
    }

    // $rax: a register, whatever variables there are.
    if(*ps->p == '$')
    {
        char   name[16];
        size_t n = 0;

        ps->p++;

        while(is_name_char(*ps->p) && n + 1 < sizeof(name)) name[n++] = *ps->p++;

        name[n] = 0;

        int reg = register_number(name);

        if(reg < 0) return fail(ps, "There is no register $%s", name);
        if(ps->skip)
        {
            value_number(out, BT_INT, 0);
            return true;
        }

        return load_register(ps, reg, out);
    }

    char name[NAME_SIZE];
    bool qualified, global;

    if(!read_name(ps, name, sizeof(name), &qualified, &global))
    {
        if(!*ps->p) return fail(ps, "The expression ends too early");

        return fail(ps, "Syntax error at \"%s\"", ps->p);
    }

    if(ps->skip)
    {
        value_number(out, BT_INT, 0);
        return true;
    }

    if(!strcmp(name, "true") || !strcmp(name, "false"))
    {
        value_number(out, ps->cxx ? BT_CXX_BOOL : BT_BOOL, name[0] == 't');
        return true;
    }

    return lookup(ps, name, qualified, global, out);
}

/** a[i]: an array's or a pointer's element. */
static bool index_value(parser *ps, value *v, const value *index)
{
    scalar i;

    if(!to_scalar(ps, index, &i)) return false;
    if(i.kind == S_FLOAT) return fail(ps, "An index must be an integer");

    tclass   cls = classify(v->type);
    xtype    element;
    uint64_t base;

    if(cls == C_ARRAY)
    {
        element = target(v->type);

        if(v->kind != V_MEMORY)
        {
            if(!to_bytes(ps, v)) return false;

            uint64_t size   = type_size(element);
            int64_t  offset = i.i * (int64_t)size;

            if(offset < 0 || (uint64_t)offset + size > VALUE_BYTES) return fail(ps, "The index is outside the value");

            uint8_t bytes[VALUE_BYTES] = {0};

            memcpy(bytes, v->bytes + offset, (size_t)size);
            value_bytes(v, element, bytes, VALUE_BYTES);
            return true;
        }

        base = v->address;
    }
    else if(cls == C_POINTER)
    {
        element = target(v->type);

        if(!read_value(ps, v, &base, 8)) return false;
    }
    else
        return fail(ps, "Only arrays and pointers can be indexed");

    uint64_t size = type_size(element);

    if(!size && classify(element) != C_RECORD) return fail(ps, "The element's size is not known");

    memset(v, 0, sizeof(*v));
    v->kind    = V_MEMORY;
    v->type    = element;
    v->address = base + (uint64_t)(i.i * (int64_t)size);
    return dereference_reference(ps, v);
}

static bool parse_postfix(parser *ps, value *out)
{
    if(!parse_primary(ps, out)) return false;

    for(;;)
    {
        if(take(ps, "[", NULL))
        {
            value index;

            if(!parse_expression(ps, &index)) return false;
            if(!take(ps, "]", NULL)) return fail(ps, "A ] is missing");
            if(!ps->skip && !index_value(ps, out, &index)) return false;

            continue;
        }

        bool arrow = take(ps, "->", NULL);

        if(arrow || take(ps, ".", NULL))
        {
            char name[NAME_SIZE];
            bool qualified, global;

            if(!read_name(ps, name, sizeof(name), &qualified, &global) || global)
                return fail(ps, "A member's name is missing");

            if(ps->skip) continue;

            if(arrow)
            {
                if(classify(out->type) != C_POINTER) return fail(ps, "-> needs a pointer");

                uint64_t address = 0;

                if(!read_value(ps, out, &address, 8)) return false;

                xtype type = target(out->type);

                memset(out, 0, sizeof(*out));
                out->kind    = V_MEMORY;
                out->address = address;
                out->type    = type;
            }

            // A qualified member names its class: a.base::id.
            const char *member = name;

            if(qualified) member = strrchr(name, ':') + 1;

            if(!member_of(ps, out, member, false)) return false;

            continue;
        }

        return true;
    }
}

/** The text of a type in a cast, and its type: C's names, the program's types by name, and pointers. */
static bool parse_type(parser *ps, xtype *out)
{
    const char *start = ps->p;
    int         longs = 0, shorts = 0;
    bool        is_unsigned = false, is_signed_kw = false, has_int = false, has_char = false, has_float = false;
    bool        has_double = false, has_void = false, has_bool = false, has_name = false;
    char        name[NAME_SIZE] = "";

    for(;;)
    {
        skip_spaces(ps);

        const char *word = ps->p;
        size_t      n    = 0;

        while(is_name_char(word[n])) n++;

#define WORD(w) (n == sizeof(w) - 1 && !strncmp(word, w, n))
        if(!n && !(word[0] == ':' && word[1] == ':')) break;

        if(WORD("const") || WORD("volatile") || WORD("struct") || WORD("union") || WORD("enum") || WORD("class") ||
           WORD("typename"))
            ps->p += n;
        else if(WORD("unsigned"))
        {
            is_unsigned = true;
            ps->p += n;
        }
        else if(WORD("signed"))
        {
            is_signed_kw = true;
            ps->p += n;
        }
        else if(WORD("long"))
        {
            longs++;
            ps->p += n;
        }
        else if(WORD("short"))
        {
            shorts++;
            ps->p += n;
        }
        else if(WORD("int"))
        {
            has_int = true;
            ps->p += n;
        }
        else if(WORD("char"))
        {
            has_char = true;
            ps->p += n;
        }
        else if(WORD("float"))
        {
            has_float = true;
            ps->p += n;
        }
        else if(WORD("double"))
        {
            has_double = true;
            ps->p += n;
        }
        else if(WORD("void"))
        {
            has_void = true;
            ps->p += n;
        }
        else if(WORD("_Bool") || WORD("bool"))
        {
            has_bool = true;
            ps->p += n;
        }
        else if(!has_name && !longs && !shorts && !is_unsigned && !is_signed_kw && !has_int && !has_char &&
                !has_float && !has_double && !has_void && !has_bool)
        {
            bool qualified, global;

            if(!read_name(ps, name, sizeof(name), &qualified, &global)) break;

            has_name = true;
        }
        else
            break;
#undef WORD
    }

    bool any = has_name || longs || shorts || is_unsigned || is_signed_kw || has_int || has_char || has_float ||
               has_double || has_void || has_bool;

    if(!any)
    {
        ps->p = start;
        return false;
    }

    // C's names as the compiler writes them, then the type of that name in the program, else C's own.
    builtin bt = BT_NONE;

    if(!has_name)
    {
        if(has_void)
            bt = BT_VOID;
        else if(has_bool)
            bt = BT_BOOL;
        else if(has_float)
            bt = BT_FLOAT;
        else if(has_double)
            bt = longs ? BT_LDOUBLE : BT_DOUBLE;
        else if(has_char)
            bt = is_unsigned ? BT_UCHAR : is_signed_kw ? BT_SCHAR : BT_CHAR;
        else if(shorts)
            bt = is_unsigned ? BT_USHORT : BT_SHORT;
        else if(longs >= 2)
            bt = is_unsigned ? BT_ULLONG : BT_LLONG;
        else if(longs)
            bt = is_unsigned ? BT_ULONG : BT_LONG;
        else
            bt = is_unsigned ? BT_UINT : BT_INT;

        snprintf(name, sizeof(name), "%s", builtins[bt].name);
    }

    xtype t     = bt_type(bt == BT_NONE ? BT_VOID : bt == BT_BOOL && ps->cxx ? BT_CXX_BOOL : bt);
    bool  found = false;

    if(bt != BT_VOID)
    {
        const src_session *session = ps->env->session;

        for(int pass = 0; pass < 2 && !found; pass++)
            for(size_t n = 0; n < session->count && !found; n++)
            {
                const src_image *image = &session->images[n];

                if(ps->image && (pass == 0) != (image == ps->image)) continue;
                if(!ps->image && pass) break;

                uint32_t type = dbg_type_named(&image->info, name);

                // In C++, bool is _Bool's name.
                if(type == DBG_NONE && bt == BT_BOOL) type = dbg_type_named(&image->info, "bool");

                if(type != DBG_NONE)
                {
                    t     = (xtype){.image = image, .type = type};
                    found = true;
                }
            }
    }

    if(has_name && !found)
    {
        ps->p = start;
        return false;
    }

    for(;;)
    {
        if(take(ps, "*", NULL))
        {
            if(t.pointers == 255) return fail(ps, "Too many pointers");

            t.pointers++;
        }
        else if(!take(ps, "const", NULL) && !take(ps, "volatile", NULL))
            break;
    }

    *out = t;
    return true;
}

/** (type) value: C's conversions of numbers and pointers. */
static bool cast_value(parser *ps, value *v, xtype type)
{
    tclass to = classify(type);

    if(to == C_VOID)
    {
        value_number(v, BT_INT, 0);
        v->type = type;
        return true;
    }

    if(to == C_RECORD || to == C_ARRAY)
    {
        // The same object seen in another type, when it is in memory: what *(T *)&x would do.
        if(v->kind != V_MEMORY) return fail(ps, "Only numbers and pointers can be converted");

        v->type      = type;
        v->has_shown = false;
        return true;
    }

    scalar  s;
    uint8_t bytes[16];
    size_t  size;

    if(!to_scalar(ps, v, &s) || !from_scalar(ps, &s, type, bytes, &size)) return false;

    value_bytes(v, type, bytes, size);
    return true;
}

static bool parse_cast(parser *ps, value *out)
{
    const char *start = ps->p;

    if(!take(ps, "(", NULL)) return false;

    xtype type;

    // A name that is a variable is not a type, as in C where a variable hides a typedef.
    skip_spaces(ps);

    const char *word = ps->p;
    size_t      n    = 0;

    while(is_name_char(word[n])) n++;

    if(n && n < NAME_SIZE)
    {
        char name[NAME_SIZE];

        memcpy(name, word, n);
        name[n] = 0;

        if(find_local(ps, name))
        {
            ps->p = start;
            return false;
        }
    }

    if(!parse_type(ps, &type) || !take(ps, ")", NULL))
    {
        ps->failed = false;
        ps->p      = start;
        return false;
    }

    if(!parse_unary(ps, out)) return false;
    if(ps->skip) return true;

    return cast_value(ps, out, type);
}

static bool parse_unary(parser *ps, value *out)
{
    skip_spaces(ps);

    const char *start = ps->p;

    if(*ps->p == '(')
    {
        if(parse_cast(ps, out)) return true;
        if(ps->failed) return false;

        ps->p = start;
    }

    char op = 0;

    if(take(ps, "-", "-="))
        op = '-';
    else if(take(ps, "+", "+="))
        op = '+';
    else if(take(ps, "!", "="))
        op = '!';
    else if(take(ps, "~", NULL))
        op = '~';
    else if(take(ps, "*", "="))
        op = '*';
    else if(take(ps, "&", "&="))
        op = '&';

    if(!op) return parse_postfix(ps, out);
    if(!parse_unary(ps, out)) return false;
    if(ps->skip) return true;

    if(op == '*')
    {
        tclass cls = classify(out->type);

        if(cls != C_POINTER && cls != C_ARRAY) return fail(ps, "Only a pointer can be followed with *");

        xtype    type = target(out->type);
        uint64_t address;

        if(cls == C_ARRAY)
        {
            if(out->kind != V_MEMORY) return fail(ps, "The array is not in memory");

            address = out->address;
        }
        else if(!read_value(ps, out, &address, 8))
            return false;

        if(classify(type) == C_VOID) return fail(ps, "A void pointer cannot be followed");

        memset(out, 0, sizeof(*out));
        out->kind    = V_MEMORY;
        out->address = address;
        out->type    = type;
        return dereference_reference(ps, out);
    }

    if(op == '&')
    {
        if(out->kind != V_MEMORY || out->bit_size) return fail(ps, "The expression has no address");

        xtype type = out->type;

        if(type.pointers == 255) return fail(ps, "Too many pointers");

        type.pointers++;
        value_number(out, BT_ULLONG, out->address);
        out->type = type;
        return true;
    }

    scalar s;

    if(!to_scalar(ps, out, &s)) return false;

    switch(op)
    {
        case '-':
            if(s.kind == S_FLOAT)
                s = make_float(-s.d);
            else
                s = make_int((int64_t)(0 - s.u), s.size, s.kind == S_UINT);
            break;
        case '~':
            if(s.kind == S_FLOAT) return fail(ps, "~ needs an integer");
            s = make_int((int64_t)~s.u, s.size, s.kind == S_UINT);
            break;
        case '!':
        {
            bool b = s.kind == S_FLOAT ? s.d == 0 : s.u == 0;

            value_truth(ps, out, b);
            return true;
        }
        default:
            break;
    }

    value_scalar(out, &s);
    return true;
}

/** C's usual arithmetic conversions: the type both operands take. */
static void convert_pair(scalar *a, scalar *b)
{
    if(a->kind == S_FLOAT || b->kind == S_FLOAT)
    {
        if(a->kind != S_FLOAT) *a = make_float(a->d);
        if(b->kind != S_FLOAT) *b = make_float(b->d);

        return;
    }

    uint8_t size        = a->size > b->size ? a->size : b->size;
    bool    is_unsigned = (a->size == size && a->kind == S_UINT) || (b->size == size && b->kind == S_UINT);

    *a = make_int(a->i, size, is_unsigned);
    *b = make_int(b->i, size, is_unsigned);
}

/** Pointer arithmetic: a pointer and an integer, or two pointers' difference. Sets @p done when it was one. */
static bool pointer_arithmetic(parser *ps, char op, value *a, value *b, bool *done)
{
    tclass ca = classify(a->type), cb = classify(b->type);
    bool   pa = ca == C_POINTER || ca == C_ARRAY, pb = cb == C_POINTER || cb == C_ARRAY;

    *done = false;

    if(!pa && !pb) return true;
    if(op != '+' && op != '-') return true;

    *done = true;

    if(pa && pb)
    {
        if(op != '-') return fail(ps, "Two pointers cannot be added");

        scalar x, y;

        if(!to_scalar(ps, a, &x) || !to_scalar(ps, b, &y)) return false;

        uint64_t size = type_size(target(a->type));

        value_number(a, BT_LLONG, (uint64_t)(((int64_t)(x.u - y.u)) / (int64_t)(size ? size : 1)));
        return true;
    }

    if(pb && op == '-') return fail(ps, "A pointer cannot be taken from a number");

    value *pointer = pa ? a : b, *number = pa ? b : a;
    scalar p, n;

    if(!to_scalar(ps, pointer, &p) || !to_scalar(ps, number, &n)) return false;
    if(n.kind == S_FLOAT) return fail(ps, "A pointer can only be moved by an integer");

    xtype type = classify(pointer->type) == C_ARRAY ? target(pointer->type) : strip(pointer->type);

    if(classify(pointer->type) == C_ARRAY) type.pointers++;

    uint64_t size  = type_size(target(type));
    int64_t  delta = n.i * (int64_t)(size ? size : 1);
    uint64_t at    = op == '+' ? p.u + (uint64_t)delta : p.u - (uint64_t)delta;

    value_number(a, BT_ULLONG, at);
    a->type = type;
    return true;
}

/** Applies a binary operator to two values into @p a. */
static bool binary(parser *ps, const char *op, value *a, value *b)
{
    if(ps->skip) return true;

    bool done;

    if(!pointer_arithmetic(ps, op[0], a, b, &done) || done) return !ps->failed;

    scalar x, y;

    if(!to_scalar(ps, a, &x) || !to_scalar(ps, b, &y)) return false;

    bool shift = !strcmp(op, "<<") || !strcmp(op, ">>");

    if(shift)
    {
        if(x.kind == S_FLOAT || y.kind == S_FLOAT) return fail(ps, "Shifts need integers");

        unsigned by = (unsigned)y.u & (x.size * 8 - 1);

        if(op[0] == '<')
            x = make_int((int64_t)(x.u << by), x.size, x.kind == S_UINT);
        else if(x.kind == S_UINT)
            x = make_int((int64_t)(x.u >> by), x.size, true);
        else
            x = make_int(x.i >> by, x.size, false);

        value_scalar(a, &x);
        return true;
    }

    convert_pair(&x, &y);

    bool   f = x.kind == S_FLOAT, u = x.kind == S_UINT;
    scalar r;
    int    compare = f ? (x.d < y.d ? -1 : x.d > y.d) : u ? (x.u < y.u ? -1 : x.u > y.u) : (x.i < y.i ? -1 : x.i > y.i);

    int truth = relation(op, compare);

    if(truth >= 0)
    {
        value_truth(ps, a, truth);
        return true;
    }

    if(op[0] == '+')
        r = f ? make_float(x.d + y.d) : make_int((int64_t)(x.u + y.u), x.size, u);
    else if(op[0] == '-')
        r = f ? make_float(x.d - y.d) : make_int((int64_t)(x.u - y.u), x.size, u);
    else if(op[0] == '*')
        r = f ? make_float(x.d * y.d) : make_int((int64_t)(x.u * y.u), x.size, u);
    else if(op[0] == '/' || op[0] == '%')
    {
        if(f)
        {
            if(op[0] == '%') return fail(ps, "%% needs integers");

            r = make_float(x.d / y.d);
        }
        else
        {
            if(!y.u) return fail(ps, "Division by zero");

            if(u)
                r = make_int((int64_t)(op[0] == '/' ? x.u / y.u : x.u % y.u), x.size, true);
            else if(x.i == INT64_MIN && y.i == -1)
                r = make_int(op[0] == '/' ? x.i : 0, x.size, false);
            else
                r = make_int(op[0] == '/' ? x.i / y.i : x.i % y.i, x.size, false);
        }
    }
    else
    {
        if(f) return fail(ps, "%s needs integers", op);

        uint64_t bits = op[0] == '&' ? x.u & y.u : op[0] == '|' ? x.u | y.u : x.u ^ y.u;

        r = make_int((int64_t)bits, x.size, u);
    }

    value_scalar(a, &r);
    return true;
}

typedef struct
{
    const char *token;
    const char *not_followed;
} op_spec;

/** One level of left-associative binary operators. */
static bool parse_level(parser *ps, value *out, int level);

static const op_spec levels[][4] = {
    {{"|", "|="}, {NULL, NULL}},
    {{"^", "="}, {NULL, NULL}},
    {{"&", "&="}, {NULL, NULL}},
    {{"==", NULL}, {"!=", NULL}, {NULL, NULL}},
    {{"<=", NULL}, {">=", NULL}, {"<", "<="}, {">", ">="}},
    {{"<<", "="}, {">>", "="}, {NULL, NULL}},
    {{"+", "+="}, {"-", "-=>"}, {NULL, NULL}},
    {{"*", "="}, {"/", "="}, {"%", "="}, {NULL, NULL}},
};

#define LEVELS (int)(sizeof(levels) / sizeof(levels[0]))

static bool parse_level(parser *ps, value *out, int level)
{
    if(level == LEVELS) return parse_unary(ps, out);
    if(!parse_level(ps, out, level + 1)) return false;

    for(;;)
    {
        const char *op = NULL;

        for(int i = 0; i < 4 && levels[level][i].token; i++)
            if(take(ps, levels[level][i].token, levels[level][i].not_followed))
            {
                op = levels[level][i].token;
                break;
            }

        if(!op) return true;

        value right;

        if(!parse_level(ps, &right, level + 1) || !binary(ps, op, out, &right)) return false;
    }
}

static bool truth_of(parser *ps, const value *v, bool *truth)
{
    scalar s;

    if(!to_scalar(ps, v, &s)) return false;

    *truth = s.kind == S_FLOAT ? s.d != 0 : s.u != 0;
    return true;
}

/** && and ||, which leave their right operand unevaluated when the left decides. */
static bool parse_logical(parser *ps, value *out, bool is_or)
{
    if(!(is_or ? parse_logical(ps, out, false) : parse_level(ps, out, 0))) return false;

    while(take(ps, is_or ? "||" : "&&", NULL))
    {
        bool left = false;

        if(!ps->skip && !truth_of(ps, out, &left)) return false;

        bool decided = is_or ? left : !left;

        if(decided) ps->skip++;

        value right;
        bool  ok = is_or ? parse_logical(ps, &right, false) : parse_level(ps, &right, 0);

        if(decided) ps->skip--;
        if(!ok) return false;

        bool result = left;

        if(!decided && !ps->skip && !truth_of(ps, &right, &result)) return false;

        value_truth(ps, out, result);
    }

    return true;
}

/** Sets @p target to @p source, converted to its type. */
static bool assign(parser *ps, value *target, const value *source)
{
    tclass to = classify(target->type);

    if(to == C_RECORD || to == C_ARRAY)
    {
        uint64_t size = type_size(target->type);

        if(type_size(source->type) != size || classify(source->type) != to)
            return fail(ps, "The value is not of the object's type");

        uint8_t *bytes = malloc(size ? (size_t)size : 1);

        if(!bytes) return fail(ps, "Not enough memory");

        bool ok = read_value(ps, source, bytes, (size_t)size) && write_value(ps, target, bytes, (size_t)size);

        free(bytes);
        return ok;
    }

    scalar  s;
    uint8_t bytes[16];
    size_t  size;

    if(!to_scalar(ps, source, &s) || !from_scalar(ps, &s, target->type, bytes, &size)) return false;

    return write_value(ps, target, bytes, size);
}

static bool parse_expression(parser *ps, value *out)
{
    bool allow = ps->allow_assign;

    ps->allow_assign = false;

    if(!parse_logical(ps, out, true)) return false;

    if(allow && take(ps, "=", "="))
    {
        value source;

        ps->allow_assign = true;

        if(!parse_expression(ps, &source)) return false;

        if(!ps->skip && !assign(ps, out, &source)) return false;
    }

    return true;
}

// ----- The frame

static bool is_cxx_language(uint16_t language)
{
    return language == DW_LANG_C_plus_plus || language == DW_LANG_C_plus_plus_11 ||
           language == DW_LANG_C_plus_plus_14 || language == DW_LANG_C_plus_plus_17 ||
           language == DW_LANG_C_plus_plus_20;
}

/**
 * Whether the expression is C++: the language of the frame's function, else, without one, whether the image (the
 * frame's or the program's) has a unit in C++.
 */
static bool frame_is_cxx(const parser *ps)
{
    const src_image *image = ps->image;

    if(!image && ps->env->session->count) image = &ps->env->session->images[0];
    if(!image) return false;

    const dbg_info *info = &image->info;

    if(ps->function && ps->function->unit < info->unit_count)
        return is_cxx_language(info->units[ps->function->unit].language);

    for(size_t i = 0; i < info->unit_count; i++)
        if(is_cxx_language(info->units[i].language)) return true;

    return false;
}

static void setup(parser *ps, const dbg_expr_env *env, const char *text, char *error, size_t error_size)
{
    memset(ps, 0, sizeof(*ps));
    ps->env        = env;
    ps->start      = text;
    ps->p          = text;
    ps->error      = error;
    ps->error_size = error_size;

    if(error && error_size) error[0] = 0;

    if(!env->frame)
    {
        ps->cxx = frame_is_cxx(ps);
        return;
    }

    // A return address is looked up one byte before it: the call is the caller's line.
    uint64_t pc = env->frame->pc - (env->frame->exact || !env->frame->pc ? 0 : 1);

    ps->image    = env->image ? env->image : src_image_at(env->session, pc);
    ps->function = env->function;

    if(ps->image)
    {
        ps->linked = pc - ps->image->bias;

        if(!ps->function) ps->function = dbg_function_at(&ps->image->info, ps->linked);
    }

    ps->cxx = frame_is_cxx(ps);
}

static bool evaluate(parser *ps, value *out)
{
    if(!parse_expression(ps, out)) return false;

    skip_spaces(ps);

    if(*ps->p) return fail(ps, "Syntax error at \"%s\"", ps->p);

    return true;
}

// ----- Showing values

static void format_bytes(parser *ps, xtype type, const uint8_t *bytes, size_t avail, sbuf *out, int nest, bool brief);

static void format_char(sbuf *out, int c, char quote)
{
    switch(c)
    {
        case '\n':
            sb_str(out, "\\n");
            return;
        case '\t':
            sb_str(out, "\\t");
            return;
        case '\r':
            sb_str(out, "\\r");
            return;
        case 0:
            sb_str(out, "\\0");
            return;
        case '\\':
            sb_str(out, "\\\\");
            return;
        default:
            break;
    }

    if(c == quote)
        sb_printf(out, "\\%c", quote);
    else if(c >= 0x20 && c < 0x7F)
        sb_printf(out, "%c", c);
    else
        sb_printf(out, "\\%03o", c & 0xFF);
}

/** A string in memory at @p address, up to its NUL. */
static void format_string_at(parser *ps, uint64_t address, sbuf *out)
{
    char text[STRING_MAX + 1];
    int  n = 0;

    // Read a character at a time near the end of a page: the string may end before it.
    while(n < STRING_MAX)
    {
        char c;

        if(!read_memory(ps, address + (uint64_t)n, &c, 1))
        {
            if(!n)
            {
                sb_str(out, " <cannot be read>");
                return;
            }

            break;
        }

        if(!c) break;

        text[n++] = c;
    }

    sb_str(out, " \"");

    for(int i = 0; i < n; i++) format_char(out, (unsigned char)text[i], '"');

    sb_str(out, n == STRING_MAX ? "\"..." : "\"");
}

static void format_enum(xtype type, int64_t value, sbuf *out)
{
    xtype           s    = strip(type);
    const dbg_type *m    = model(&s);
    const dbg_info *info = &s.image->info;

    for(uint32_t i = 0; i < m->member_count; i++)
        if(info->members[m->first_member + i].value == value)
        {
            sb_str(out, info->members[m->first_member + i].name);
            return;
        }

    // Flags: each bit an enumerator's.
    uint64_t left  = (uint64_t)value;
    sbuf     names = {0};

    for(uint32_t i = 0; i < m->member_count && left; i++)
    {
        uint64_t bits = (uint64_t)info->members[m->first_member + i].value;

        if(bits && (left & bits) == bits)
        {
            sb_printf(&names, "%s%s", names.length ? " | " : "", info->members[m->first_member + i].name);
            left &= ~bits;
        }
    }

    if(!left && value && names.length)
        sb_printf(out, "(%s)", sb_text(&names));
    else
        sb_printf(out, "%lld", (long long)value);

    free(names.text);
}

static void format_scalar(parser *ps, xtype type, const uint8_t *bytes, size_t avail, sbuf *out)
{
    tclass   cls  = classify(type);
    uint64_t size = type_size(type);

    if(size > avail || size > 16)
    {
        sb_str(out, "<cannot be read>");
        return;
    }

    if(cls == C_FLOAT)
    {
        double d;
        float  f;

        if(size == 4)
        {
            memcpy(&f, bytes, 4);
            sb_printf(out, "%.9g", (double)f);
        }
        else if(size == 8)
        {
            memcpy(&d, bytes, 8);
            sb_printf(out, "%.17g", d);
        }
        else
            sb_printf(out, "%.17g", extended_to_double(bytes));

        return;
    }

    uint64_t raw = 0;

    memcpy(&raw, bytes, size > 8 ? 8 : (size_t)size);

    bool    sign  = is_signed(type) && cls != C_POINTER;
    int64_t value = (int64_t)raw;

    if(sign && size < 8 && raw >> (size * 8 - 1) & 1) value = (int64_t)(raw | ~0ull << (size * 8));

    switch(cls)
    {
        case C_BOOL:
            if(raw <= 1)
                sb_str(out, raw ? "true" : "false");
            else
                sb_printf(out, "%llu", (unsigned long long)raw);
            return;
        case C_ENUM:
            format_enum(type, value, out);
            return;
        case C_POINTER:
        case C_REFERENCE:
        {
            sb_printf(out, cls == C_REFERENCE ? "@0x%016llX" : "0x%016llX", (unsigned long long)raw);

            if(cls == C_REFERENCE) return;

            xtype to = target(type);

            if(raw && is_char(to) && type_size(to) == 1)
                format_string_at(ps, raw, out);
            else if(raw && points_to_code(type))
            {
                char name[NAME_SIZE];

                if(src_symbolize(ps->env->session, raw, name, sizeof(name))) sb_printf(out, " <%s>", name);
            }

            return;
        }
        default:
            break;
    }

    if(sign)
        sb_printf(out, "%lld", (long long)value);
    else
        sb_printf(out, "%llu", (unsigned long long)raw);

    if(is_char(type))
    {
        sb_str(out, " '");
        format_char(out, (int)(raw & 0xFF), '\'');
        sb_str(out, "'");
    }
}

static void format_record(parser *ps, xtype type, const uint8_t *bytes, size_t avail, sbuf *out, int nest, bool brief)
{
    xtype           s = strip(type);
    const dbg_type *m = model(&s);

    if(brief || nest >= NEST_MAX)
    {
        sb_str(out, "{...}");
        return;
    }

    if(m->declaration)
    {
        sb_str(out, "<incomplete type>");
        return;
    }

    const dbg_info *info  = &s.image->info;
    bool            first = true;

    sb_str(out, "{");

    for(uint32_t i = 0; i < m->member_count; i++)
    {
        const dbg_member *member = &info->members[m->first_member + i];
        xtype             mt     = {.image = s.image, .type = member->type};

        if(member->kind != DBG_MEMBER_FIELD && member->kind != DBG_MEMBER_BASE) continue;

        sb_str(out, first ? "" : ", ");
        first = false;

        if(member->kind == DBG_MEMBER_BASE)
        {
            char name[TYPE_TEXT_SIZE];

            type_text(mt, name, sizeof(name));
            sb_printf(out, "<%s> = ", name);

            if(member->is_virtual)
            {
                sb_str(out, "<virtual>");
                continue;
            }
        }
        else if(member->name)
            sb_printf(out, "%s = ", member->name);

        if(member->offset > avail)
        {
            sb_str(out, "<cannot be read>");
            continue;
        }

        if(member->bit_size)
        {
            unsigned first_bit = member->bit_offset - (unsigned)member->offset * 8;
            uint64_t raw       = 0, bits;
            size_t   have      = avail - (size_t)member->offset;

            memcpy(&raw, bytes + member->offset, have < 8 ? have : 8);
            bits = raw >> first_bit & (member->bit_size < 64 ? (1ull << member->bit_size) - 1 : ~0ull);

            if(is_signed(mt) && bits >> (member->bit_size - 1) & 1) bits |= ~0ull << member->bit_size;

            uint8_t field[8];

            memcpy(field, &bits, 8);
            format_bytes(ps, mt, field, 8, out, nest + 1, brief);
            continue;
        }

        format_bytes(ps, mt, bytes + member->offset, avail - (size_t)member->offset, out, nest + 1, brief);

        if(out->length > 16384)
        {
            sb_str(out, "...");
            break;
        }
    }

    sb_str(out, "}");
}

static void format_array(parser *ps, xtype type, const uint8_t *bytes, size_t avail, sbuf *out, int nest, bool brief)
{
    xtype    element = target(type);
    uint64_t size    = type_size(element);
    uint64_t total   = type_size(type);
    uint64_t count   = size ? total / size : 0;

    // A character array is a string: up to its NUL when only NULs follow it.
    if(is_char(element) && size == 1)
    {
        uint64_t end = count < avail ? count : avail;
        uint64_t n   = end;

        while(n && !bytes[n - 1]) n--;

        bool cut = n > STRING_MAX;

        if(cut) n = STRING_MAX;

        sb_str(out, "\"");

        for(uint64_t i = 0; i < n; i++) format_char(out, bytes[i], '"');

        sb_str(out, cut ? "\"..." : "\"");
        return;
    }

    if(brief || nest >= NEST_MAX)
    {
        sb_str(out, "{...}");
        return;
    }

    sb_str(out, "{");

    for(uint64_t i = 0; i < count; i++)
    {
        if(i == ELEMENTS_MAX || (i + 1) * size > avail)
        {
            sb_str(out, i ? ", ..." : "...");
            break;
        }

        if(i) sb_str(out, ", ");

        format_bytes(ps, element, bytes + i * size, avail - (size_t)(i * size), out, nest + 1, brief);
    }

    sb_str(out, "}");
}

static void format_bytes(parser *ps, xtype type, const uint8_t *bytes, size_t avail, sbuf *out, int nest, bool brief)
{
    switch(classify(type))
    {
        case C_RECORD:
            format_record(ps, type, bytes, avail, out, nest, brief);
            return;
        case C_ARRAY:
            format_array(ps, type, bytes, avail, out, nest, brief);
            return;
        case C_VOID:
            sb_str(out, "void");
            return;
        case C_FUNCTION:
            sb_str(out, "<function>");
            return;
        case C_UNKNOWN:
            sb_str(out, "<unknown type>");
            return;
        default:
            format_scalar(ps, type, bytes, avail, out);
            return;
    }
}

/** Shows a value in its type; false when it cannot be read. */
static bool format_value(parser *ps, const value *v, sbuf *out, bool brief)
{
    tclass cls = classify(v->type);

    if(cls == C_FUNCTION)
    {
        char name[NAME_SIZE];

        sb_printf(out, "0x%016llX", (unsigned long long)v->address);

        if(src_symbolize(ps->env->session, v->address, name, sizeof(name))) sb_printf(out, " <%s>", name);

        return true;
    }

    if(cls == C_VOID)
    {
        sb_str(out, "void");
        return true;
    }

    uint64_t size = type_size(v->type);
    uint64_t read = size > OBJECT_MAX ? OBJECT_MAX : size;

    // A bit field is read into a whole integer.
    if(v->bit_size && read < 8) read = 8;

    uint8_t *bytes = malloc(read ? (size_t)read : 1);

    if(!bytes) return fail(ps, "Not enough memory");

    bool ok = read_value(ps, v, bytes, (size_t)read);

    // An object at the end of what can be read: what there is of it.
    if(!ok && v->kind == V_MEMORY && !v->bit_size)
    {
        size_t have = 0;

        while(have < read && read_memory(ps, v->address + have, bytes + have, 1)) have++;

        if(have)
        {
            ps->failed = false;
            ok         = true;
            read       = have;
        }
    }

    if(ok) format_bytes(ps, v->type, bytes, (size_t)read, out, 0, brief);

    free(bytes);
    return ok;
}

static void value_type_text(const value *v, char *out, size_t size)
{ type_text(v->has_shown ? v->shown : v->type, out, size); }

// ----- The interface

bool dbg_expr_print(const dbg_expr_env *env, const char *text, FILE *out)
{
    char   error[256];
    parser ps;
    value  v;
    sbuf   shown = {0};

    setup(&ps, env, text, error, sizeof(error));
    ps.allow_assign = true;

    bool ok = evaluate(&ps, &v) && format_value(&ps, &v, &shown, false);

    if(ok)
    {
        char type[TYPE_TEXT_SIZE];

        value_type_text(&v, type, sizeof(type));
        fprintf(out, "(%s) %s\n", type, sb_text(&shown));
    }
    else
        fprintf(out, "%s\n", error[0] ? error : "The expression cannot be evaluated");

    free(shown.text);
    return ok;
}

bool dbg_expr_truth(const dbg_expr_env *env, const char *text, bool *truth, char *error, size_t error_size)
{
    parser ps;
    value  v;

    setup(&ps, env, text, error, error_size);

    return evaluate(&ps, &v) && truth_of(&ps, &v, truth);
}

bool dbg_expr_number(const dbg_expr_env *env, const char *text, uint64_t *number, char *error, size_t error_size)
{
    parser ps;
    value  v;
    scalar s;

    setup(&ps, env, text, error, error_size);

    if(!evaluate(&ps, &v) || !to_scalar(&ps, &v, &s)) return false;

    *number = s.kind == S_FLOAT ? (uint64_t)(int64_t)s.d : s.u;
    return true;
}

bool dbg_expr_lvalue(const dbg_expr_env *env, const char *text, uint64_t *address, uint64_t *size, char *error,
                     size_t error_size)
{
    parser ps;
    value  v;

    setup(&ps, env, text, error, error_size);

    if(!evaluate(&ps, &v)) return false;
    if(v.kind != V_MEMORY || v.bit_size) return fail(&ps, "The expression is not an object in memory");

    *address = v.address;
    *size    = type_size(v.type);
    return true;
}

void dbg_expr_variable_text(const dbg_expr_env *env, const src_image *image, const dbg_variable *variable, bool brief,
                            char *out, size_t size)
{
    char   error[256];
    parser ps;
    value  v;
    sbuf   shown = {0};

    setup(&ps, env, "", error, sizeof(error));

    bool ok = load_variable(&ps, image, variable, &v) && format_value(&ps, &v, &shown, brief);

    if(brief)
        snprintf(out, size, "%s=%s", variable->name, ok ? sb_text(&shown) : "<not available>");
    else
    {
        char declared[TYPE_TEXT_SIZE];

        dbg_type_text(&image->info, variable->type, variable->name, declared, sizeof(declared));
        snprintf(out, size, "%s = %s", declared, ok ? sb_text(&shown) : error);
    }

    free(shown.text);
}