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
 * @file dwexpr.c
 * @brief DWARF expressions evaluated to locations, the objects at them read and written, and location lists.
 *
 * Written from the DWARF 4 and 5 specifications (sections 2.5, 2.6 and 7.7). The stack holds values of the generic
 * type (address-sized, unsigned but compared and divided as signed) or, after DWARF 5's typed operations, of a base
 * type of 1 to 8 bytes. An entry value cannot be known without the caller's frame at the call, so the piece it is in,
 * or the whole location, is DWLOC_UNAVAILABLE.
 */

#include "dwexpr.h"

#include <string.h>

void dwreader_init(dwreader *r, const uint8_t *data, size_t size)
{
    r->start = data;
    r->p     = data;
    r->end   = data ? data + size : data;
    r->error = false;
}

static bool reader_has(dwreader *r, uint64_t size)
{
    if(r->error || size > (uint64_t)(r->end - r->p))
    {
        r->error = true;
        return false;
    }
    return true;
}

uint64_t dwreader_unsigned(dwreader *r, unsigned size)
{
    if(!reader_has(r, size)) return 0;
    uint64_t value = 0;
    for(unsigned i = 0; i < size; i++) value |= (uint64_t)r->p[i] << (8 * i);
    r->p += size;
    return value;
}

int64_t dwreader_signed(dwreader *r, unsigned size)
{
    uint64_t value = dwreader_unsigned(r, size);
    if(size < 8 && size > 0 && (value >> (8 * size - 1)) & 1) value |= ~0ull << (8 * size);
    return (int64_t)value;
}

uint8_t dwreader_u8(dwreader *r) { return (uint8_t)dwreader_unsigned(r, 1); }

uint16_t dwreader_u16(dwreader *r) { return (uint16_t)dwreader_unsigned(r, 2); }

uint32_t dwreader_u32(dwreader *r) { return (uint32_t)dwreader_unsigned(r, 4); }

uint64_t dwreader_u64(dwreader *r) { return dwreader_unsigned(r, 8); }

uint64_t dwreader_uleb(dwreader *r)
{
    uint64_t value = 0;
    unsigned shift = 0;
    for(;;)
    {
        if(!reader_has(r, 1)) return 0;
        uint8_t byte = *r->p++;
        if(shift < 64) value |= (uint64_t)(byte & 0x7F) << shift;
        shift += 7;
        if(!(byte & 0x80)) return value;
    }
}

int64_t dwreader_sleb(dwreader *r)
{
    uint64_t value = 0;
    unsigned shift = 0;
    uint8_t  byte;
    do
    {
        if(!reader_has(r, 1)) return 0;
        byte = *r->p++;
        if(shift < 64) value |= (uint64_t)(byte & 0x7F) << shift;
        shift += 7;
    } while(byte & 0x80);
    if(shift < 64 && (byte & 0x40)) value |= ~0ull << shift;
    return (int64_t)value;
}

const void *dwreader_skip(dwreader *r, uint64_t size)
{
    if(!reader_has(r, size)) return NULL;
    const void *at = r->p;
    r->p += size;
    return at;
}

size_t dwreader_offset(const dwreader *r) { return (size_t)(r->p - r->start); }

// The operations, DWARF 5's table 7.9 and the GNU ones compilers still emit.
enum
{
    OP_ADDR                = 0x03,
    OP_DEREF               = 0x06,
    OP_CONST1U             = 0x08,
    OP_CONST1S             = 0x09,
    OP_CONST2U             = 0x0A,
    OP_CONST2S             = 0x0B,
    OP_CONST4U             = 0x0C,
    OP_CONST4S             = 0x0D,
    OP_CONST8U             = 0x0E,
    OP_CONST8S             = 0x0F,
    OP_CONSTU              = 0x10,
    OP_CONSTS              = 0x11,
    OP_DUP                 = 0x12,
    OP_DROP                = 0x13,
    OP_OVER                = 0x14,
    OP_PICK                = 0x15,
    OP_SWAP                = 0x16,
    OP_ROT                 = 0x17,
    OP_XDEREF              = 0x18,
    OP_ABS                 = 0x19,
    OP_AND                 = 0x1A,
    OP_DIV                 = 0x1B,
    OP_MINUS               = 0x1C,
    OP_MOD                 = 0x1D,
    OP_MUL                 = 0x1E,
    OP_NEG                 = 0x1F,
    OP_NOT                 = 0x20,
    OP_OR                  = 0x21,
    OP_PLUS                = 0x22,
    OP_PLUS_UCONST         = 0x23,
    OP_SHL                 = 0x24,
    OP_SHR                 = 0x25,
    OP_SHRA                = 0x26,
    OP_XOR                 = 0x27,
    OP_BRA                 = 0x28,
    OP_EQ                  = 0x29,
    OP_GE                  = 0x2A,
    OP_GT                  = 0x2B,
    OP_LE                  = 0x2C,
    OP_LT                  = 0x2D,
    OP_NE                  = 0x2E,
    OP_SKIP                = 0x2F,
    OP_LIT0                = 0x30,
    OP_LIT31               = 0x4F,
    OP_REG0                = 0x50,
    OP_REG31               = 0x6F,
    OP_BREG0               = 0x70,
    OP_BREG31              = 0x8F,
    OP_REGX                = 0x90,
    OP_FBREG               = 0x91,
    OP_BREGX               = 0x92,
    OP_PIECE               = 0x93,
    OP_DEREF_SIZE          = 0x94,
    OP_XDEREF_SIZE         = 0x95,
    OP_NOP                 = 0x96,
    OP_PUSH_OBJECT_ADDRESS = 0x97,
    OP_CALL2               = 0x98,
    OP_CALL4               = 0x99,
    OP_CALL_REF            = 0x9A,
    OP_FORM_TLS_ADDRESS    = 0x9B,
    OP_CALL_FRAME_CFA      = 0x9C,
    OP_BIT_PIECE           = 0x9D,
    OP_IMPLICIT_VALUE      = 0x9E,
    OP_STACK_VALUE         = 0x9F,
    OP_IMPLICIT_POINTER    = 0xA0,
    OP_ADDRX               = 0xA1,
    OP_CONSTX              = 0xA2,
    OP_ENTRY_VALUE         = 0xA3,
    OP_CONST_TYPE          = 0xA4,
    OP_REGVAL_TYPE         = 0xA5,
    OP_DEREF_TYPE          = 0xA6,
    OP_XDEREF_TYPE         = 0xA7,
    OP_CONVERT             = 0xA8,
    OP_REINTERPRET         = 0xA9,
    OP_GNU_PUSH_TLS        = 0xE0,
    OP_GNU_UNINIT          = 0xF0,
    OP_GNU_IMPLICIT_PTR    = 0xF2,
    OP_GNU_ENTRY_VALUE     = 0xF3,
    OP_GNU_CONST_TYPE      = 0xF4,
    OP_GNU_REGVAL_TYPE     = 0xF5,
    OP_GNU_DEREF_TYPE      = 0xF6,
    OP_GNU_CONVERT         = 0xF7,
    OP_GNU_PARAMETER_REF   = 0xFA,
    OP_GNU_ADDR_INDEX      = 0xFB,
    OP_GNU_CONST_INDEX     = 0xFC,
    OP_GNU_VARIABLE_VALUE  = 0xFD,
};

#define OPS_MAX   100000
#define CALLS_MAX 8

// A value's type: the generic one, or a base type's class and size.
enum
{
    TYPE_GENERIC,
    TYPE_SIGNED,
    TYPE_UNSIGNED,
    TYPE_FLOAT,
};

typedef struct
{
    uint64_t value;
    uint8_t  size;
    uint8_t  type;
} entry;

typedef struct
{
    const dwexpr_context *ctx;
    entry                 stack[DWEXPR_STACK_MAX];
    size_t                depth;
    unsigned              ops;
    dwloc                *result;
    dwloc_piece           current;  // The location the operations so far describe, before a piece ends it.
    bool                  has_current;
    bool                  unavailable;  // An entry value: skip to the next piece.
} machine;

static uint64_t size_mask(unsigned size) { return size >= 8 ? ~0ull : (1ull << (8 * size)) - 1; }

static int64_t as_signed(entry e)
{
    uint64_t v = e.value & size_mask(e.size);
    if(e.size < 8 && (v >> (8 * e.size - 1)) & 1) v |= ~size_mask(e.size);
    return (int64_t)v;
}

static entry generic(const machine *m, uint64_t value)
{ return (entry){.value = value & size_mask(m->ctx->address_size), .size = m->ctx->address_size}; }

static dwexpr_status push(machine *m, entry e)
{
    if(m->depth >= DWEXPR_STACK_MAX) return DWEXPR_STACK;
    e.value &= size_mask(e.size);
    m->stack[m->depth++] = e;
    return DWEXPR_OK;
}

static dwexpr_status push_generic(machine *m, uint64_t value) { return push(m, generic(m, value)); }

static dwexpr_status pop(machine *m, entry *e)
{
    if(!m->depth) return DWEXPR_STACK;
    *e = m->stack[--m->depth];
    return DWEXPR_OK;
}

static dwexpr_status type_of(machine *m, uint64_t die, uint8_t *type, uint8_t *size)
{
    if(!die)
    {
        *type = TYPE_GENERIC;
        *size = m->ctx->address_size;
        return DWEXPR_OK;
    }
    dwexpr_type t;
    if(!m->ctx->base_type || !m->ctx->base_type(m->ctx->user, die, &t)) return DWEXPR_UNSUPPORTED;
    if(!t.size || t.size > 8) return DWEXPR_UNSUPPORTED;
    *size = t.size;
    if(t.encoding == DW_ATE_FLOAT)
        *type = TYPE_FLOAT;
    else if(t.encoding == DW_ATE_SIGNED || t.encoding == DW_ATE_SIGNED_CHAR)
        *type = TYPE_SIGNED;
    else
        *type = TYPE_UNSIGNED;
    return DWEXPR_OK;
}

static double float_of(entry e)
{
    if(e.size == 4)
    {
        float    f;
        uint32_t bits = (uint32_t)e.value;
        memcpy(&f, &bits, 4);
        return f;
    }
    double d;
    memcpy(&d, &e.value, 8);
    return d;
}

static entry float_entry(double d, uint8_t size)
{
    entry e = {.size = size, .type = TYPE_FLOAT};
    if(size == 4)
    {
        float    f = (float)d;
        uint32_t bits;
        memcpy(&bits, &f, 4);
        e.value = bits;
    }
    else
        memcpy(&e.value, &d, 8);
    return e;
}

static dwexpr_status read_memory(machine *m, uint64_t address, unsigned size, uint64_t *value)
{
    uint8_t bytes[8] = {0};
    if(!m->ctx->read_memory) return DWEXPR_UNSUPPORTED;
    if(size > 8 || !m->ctx->read_memory(m->ctx->user, address, bytes, size)) return DWEXPR_MEMORY;
    *value = 0;
    for(unsigned i = 0; i < size; i++) *value |= (uint64_t)bytes[i] << (8 * i);
    return DWEXPR_OK;
}

static dwexpr_status read_register(const dwexpr_context *ctx, unsigned reg, unsigned size, uint64_t *value)
{
    uint8_t bytes[8] = {0};
    if(!ctx->read_register) return DWEXPR_UNSUPPORTED;
    if(size > 8 || !ctx->read_register(ctx->user, reg, bytes, size)) return DWEXPR_REGISTER;
    *value = 0;
    for(unsigned i = 0; i < size; i++) *value |= (uint64_t)bytes[i] << (8 * i);
    return DWEXPR_OK;
}

// Skips an operation's operands, for the operations after an entry value that are not evaluated.
static void skip_operands(machine *m, uint8_t op, dwreader *r)
{
    switch(op)
    {
        case OP_ADDR:
            dwreader_skip(r, m->ctx->address_size);
            break;
        case OP_CONST1U:
        case OP_CONST1S:
        case OP_PICK:
        case OP_DEREF_SIZE:
        case OP_XDEREF_SIZE:
            dwreader_skip(r, 1);
            break;
        case OP_CONST2U:
        case OP_CONST2S:
        case OP_BRA:
        case OP_SKIP:
        case OP_CALL2:
            dwreader_skip(r, 2);
            break;
        case OP_CONST4U:
        case OP_CONST4S:
        case OP_CALL4:
        case OP_GNU_PARAMETER_REF:
            dwreader_skip(r, 4);
            break;
        case OP_CONST8U:
        case OP_CONST8S:
            dwreader_skip(r, 8);
            break;
        case OP_CALL_REF:
        case OP_GNU_VARIABLE_VALUE:
            dwreader_skip(r, m->ctx->offset_size);
            break;
        case OP_CONSTU:
        case OP_CONSTS:
        case OP_PLUS_UCONST:
        case OP_REGX:
        case OP_FBREG:
        case OP_PIECE:
        case OP_ADDRX:
        case OP_CONSTX:
        case OP_CONVERT:
        case OP_REINTERPRET:
        case OP_GNU_CONVERT:
        case OP_GNU_ADDR_INDEX:
        case OP_GNU_CONST_INDEX:
            dwreader_uleb(r);
            break;
        case OP_BREGX:
        case OP_BIT_PIECE:
        case OP_REGVAL_TYPE:
        case OP_GNU_REGVAL_TYPE:
            dwreader_uleb(r);
            dwreader_uleb(r);
            break;
        case OP_IMPLICIT_VALUE:
        case OP_ENTRY_VALUE:
        case OP_GNU_ENTRY_VALUE:
            dwreader_skip(r, dwreader_uleb(r));
            break;
        case OP_IMPLICIT_POINTER:
        case OP_GNU_IMPLICIT_PTR:
            dwreader_skip(r, m->ctx->version == 2 ? m->ctx->address_size : m->ctx->offset_size);
            dwreader_sleb(r);
            break;
        case OP_CONST_TYPE:
        case OP_GNU_CONST_TYPE:
            dwreader_uleb(r);
            dwreader_skip(r, dwreader_u8(r));
            break;
        case OP_DEREF_TYPE:
        case OP_XDEREF_TYPE:
        case OP_GNU_DEREF_TYPE:
            dwreader_skip(r, 1);
            dwreader_uleb(r);
            break;
        default:
            if(op >= OP_BREG0 && op <= OP_BREG31) dwreader_sleb(r);
            break;
    }
}

// Ends the location the operations so far describe as a piece of bit_size bits.
static dwexpr_status end_piece(machine *m, uint64_t bit_size, uint64_t bit_offset)
{
    dwloc_piece piece = m->current;
    if(m->unavailable)
        piece = (dwloc_piece){.kind = DWLOC_UNAVAILABLE};
    else if(!m->has_current)
    {
        if(m->depth)
        {
            piece = (dwloc_piece){.kind = DWLOC_MEMORY, .value = m->stack[m->depth - 1].value};
            m->depth--;
        }
        else
            piece = (dwloc_piece){.kind = DWLOC_EMPTY};
    }
    else if(piece.kind == DWLOC_VALUE && m->depth)
        m->depth--;
    if(m->result->count >= DWEXPR_PIECES_MAX) return DWEXPR_LIMIT;
    piece.bit_size                        = bit_size;
    piece.bit_offset                      = bit_offset;
    m->result->pieces[m->result->count++] = piece;
    m->has_current                        = false;
    m->unavailable                        = false;
    return DWEXPR_OK;
}

static void set_current(machine *m, dwloc_piece piece)
{
    m->current     = piece;
    m->has_current = true;
}

static dwexpr_status binary(machine *m, uint8_t op)
{
    entry         b, a;
    dwexpr_status status;
    if((status = pop(m, &b)) != DWEXPR_OK || (status = pop(m, &a)) != DWEXPR_OK) return status;
    entry r = a;
    if(a.type == TYPE_FLOAT || b.type == TYPE_FLOAT)
    {
        double x = float_of(a), y = float_of(b), z = 0;
        switch(op)
        {
            case OP_PLUS:
                z = x + y;
                break;
            case OP_MINUS:
                z = x - y;
                break;
            case OP_MUL:
                z = x * y;
                break;
            case OP_DIV:
                z = x / y;
                break;
            case OP_EQ:
                return push_generic(m, x == y);
            case OP_NE:
                return push_generic(m, x != y);
            case OP_LT:
                return push_generic(m, x < y);
            case OP_LE:
                return push_generic(m, x <= y);
            case OP_GT:
                return push_generic(m, x > y);
            case OP_GE:
                return push_generic(m, x >= y);
            default:
                return DWEXPR_UNSUPPORTED;
        }
        return push(m, float_entry(z, a.size));
    }
    bool     is_unsigned = a.type == TYPE_UNSIGNED;
    uint64_t x = a.value, y = b.value;
    int64_t  sx = as_signed(a), sy = as_signed(b);
    switch(op)
    {
        case OP_AND:
            r.value = x & y;
            break;
        case OP_OR:
            r.value = x | y;
            break;
        case OP_XOR:
            r.value = x ^ y;
            break;
        case OP_PLUS:
            r.value = x + y;
            break;
        case OP_MINUS:
            r.value = x - y;
            break;
        case OP_MUL:
            r.value = x * y;
            break;
        case OP_DIV:
            if(!y) return DWEXPR_DIVIDE;
            if(is_unsigned)
                r.value = x / y;
            else if(sx == INT64_MIN && sy == -1)
                r.value = x;
            else
                r.value = (uint64_t)(sx / sy);
            break;
        case OP_MOD:
            // DWARF 5 leaves the generic type's modulo unsigned, as GDB and LLVM do.
            if(!y) return DWEXPR_DIVIDE;
            if(a.type == TYPE_SIGNED)
                r.value = sy == -1 ? 0 : (uint64_t)(sx % sy);
            else
                r.value = x % y;
            break;
        case OP_SHL:
            r.value = y >= 64 ? 0 : x << y;
            break;
        case OP_SHR:
            r.value = y >= 64 ? 0 : (x & size_mask(a.size)) >> y;
            break;
        case OP_SHRA:
            r.value = (uint64_t)(y >= 64 ? (sx < 0 ? -1 : 0) : sx >> y);
            break;
        case OP_EQ:
        case OP_NE:
        case OP_LT:
        case OP_LE:
        case OP_GT:
        case OP_GE:
        {
            int  c = is_unsigned ? (x < y ? -1 : x > y) : (sx < sy ? -1 : sx > sy);
            bool t;
            switch(op)
            {
                case OP_EQ:
                    t = c == 0;
                    break;
                case OP_NE:
                    t = c != 0;
                    break;
                case OP_LT:
                    t = c < 0;
                    break;
                case OP_LE:
                    t = c <= 0;
                    break;
                case OP_GT:
                    t = c > 0;
                    break;
                default:
                    t = c >= 0;
                    break;
            }
            return push_generic(m, t);
        }
        default:
            return DWEXPR_MALFORMED;
    }
    return push(m, r);
}

static dwexpr_status convert(machine *m, uint64_t die, bool reinterpret)
{
    entry         e;
    uint8_t       type, size;
    dwexpr_status status;
    if((status = pop(m, &e)) != DWEXPR_OK || (status = type_of(m, die, &type, &size)) != DWEXPR_OK) return status;
    entry r = {.size = size, .type = type};
    if(reinterpret)
        r.value = e.value;
    else if(type == TYPE_FLOAT && e.type != TYPE_FLOAT)
        r = float_entry(e.type == TYPE_UNSIGNED || e.type == TYPE_GENERIC ? (double)e.value : (double)as_signed(e),
                        size);
    else if(type == TYPE_FLOAT)
        r = float_entry(float_of(e), size);
    else if(e.type == TYPE_FLOAT)
        r.value = type == TYPE_SIGNED ? (uint64_t)(int64_t)float_of(e) : (uint64_t)float_of(e);
    else
        r.value = e.type == TYPE_SIGNED ? (uint64_t)as_signed(e) : e.value;
    return push(m, r);
}

static dwexpr_status run(machine *m, const uint8_t *expr, size_t size, unsigned calls)
{
    const dwexpr_context *ctx = m->ctx;
    dwreader              r;
    dwexpr_status         status = DWEXPR_OK;
    dwreader_init(&r, expr, size);

    while(r.p < r.end)
    {
        if(++m->ops > OPS_MAX) return DWEXPR_LIMIT;
        uint8_t op = dwreader_u8(&r);
        entry   a, b, c;

        if(m->unavailable && op != OP_PIECE && op != OP_BIT_PIECE)
        {
            skip_operands(m, op, &r);
            if(r.error) return DWEXPR_MALFORMED;
            continue;
        }
        // Only a piece may follow an operation that names a location rather than computing an address.
        if(m->has_current && op != OP_PIECE && op != OP_BIT_PIECE && op != OP_NOP) return DWEXPR_MALFORMED;

        if(op >= OP_LIT0 && op <= OP_LIT31)
            status = push_generic(m, op - OP_LIT0);
        else if(op >= OP_REG0 && op <= OP_REG31)
            set_current(m, (dwloc_piece){.kind = DWLOC_REGISTER, .value = op - OP_REG0});
        else if(op >= OP_BREG0 && op <= OP_BREG31)
        {
            int64_t  offset = dwreader_sleb(&r);
            uint64_t value;
            if((status = read_register(ctx, op - OP_BREG0, 8, &value)) == DWEXPR_OK)
                status = push_generic(m, value + (uint64_t)offset);
        }
        else
            switch(op)
            {
                case OP_ADDR:
                    status = push_generic(m, dwreader_unsigned(&r, ctx->address_size) + ctx->bias);
                    break;
                case OP_DEREF:
                case OP_DEREF_SIZE:
                {
                    unsigned n = op == OP_DEREF ? ctx->address_size : dwreader_u8(&r);
                    uint64_t value;
                    if(r.error) break;
                    if(!n || n > 8) return DWEXPR_MALFORMED;
                    if((status = pop(m, &a)) != DWEXPR_OK) break;
                    if((status = read_memory(m, a.value, n, &value)) == DWEXPR_OK) status = push_generic(m, value);
                    break;
                }
                case OP_DEREF_TYPE:
                case OP_GNU_DEREF_TYPE:
                {
                    unsigned n   = dwreader_u8(&r);
                    uint64_t die = dwreader_uleb(&r), value;
                    uint8_t  type, tsize;
                    if(r.error) break;
                    if(!n || n > 8) return DWEXPR_MALFORMED;
                    if((status = type_of(m, die, &type, &tsize)) != DWEXPR_OK || (status = pop(m, &a)) != DWEXPR_OK)
                        break;
                    if((status = read_memory(m, a.value, n, &value)) == DWEXPR_OK)
                        status = push(m, (entry){.value = value, .size = tsize, .type = type});
                    break;
                }
                case OP_CONST1U:
                    status = push_generic(m, dwreader_unsigned(&r, 1));
                    break;
                case OP_CONST1S:
                    status = push_generic(m, (uint64_t)dwreader_signed(&r, 1));
                    break;
                case OP_CONST2U:
                    status = push_generic(m, dwreader_unsigned(&r, 2));
                    break;
                case OP_CONST2S:
                    status = push_generic(m, (uint64_t)dwreader_signed(&r, 2));
                    break;
                case OP_CONST4U:
                    status = push_generic(m, dwreader_unsigned(&r, 4));
                    break;
                case OP_CONST4S:
                    status = push_generic(m, (uint64_t)dwreader_signed(&r, 4));
                    break;
                case OP_CONST8U:
                case OP_CONST8S:
                    status = push_generic(m, dwreader_unsigned(&r, 8));
                    break;
                case OP_CONSTU:
                    status = push_generic(m, dwreader_uleb(&r));
                    break;
                case OP_CONSTS:
                    status = push_generic(m, (uint64_t)dwreader_sleb(&r));
                    break;
                case OP_DUP:
                    if(!m->depth) return DWEXPR_STACK;
                    status = push(m, m->stack[m->depth - 1]);
                    break;
                case OP_DROP:
                    status = pop(m, &a);
                    break;
                case OP_OVER:
                    if(m->depth < 2) return DWEXPR_STACK;
                    status = push(m, m->stack[m->depth - 2]);
                    break;
                case OP_PICK:
                {
                    uint8_t index = dwreader_u8(&r);
                    if(r.error) break;
                    if(index >= m->depth) return DWEXPR_STACK;
                    status = push(m, m->stack[m->depth - 1 - index]);
                    break;
                }
                case OP_SWAP:
                    if(m->depth < 2) return DWEXPR_STACK;
                    a                      = m->stack[m->depth - 1];
                    m->stack[m->depth - 1] = m->stack[m->depth - 2];
                    m->stack[m->depth - 2] = a;
                    break;
                case OP_ROT:
                    // The top moves to third place; the second and third move up one.
                    if(m->depth < 3) return DWEXPR_STACK;
                    a                      = m->stack[m->depth - 1];
                    b                      = m->stack[m->depth - 2];
                    c                      = m->stack[m->depth - 3];
                    m->stack[m->depth - 1] = b;
                    m->stack[m->depth - 2] = c;
                    m->stack[m->depth - 3] = a;
                    break;
                case OP_ABS:
                    if((status = pop(m, &a)) != DWEXPR_OK) break;
                    if(a.type == TYPE_FLOAT)
                    {
                        double d = float_of(a);
                        status   = push(m, float_entry(d < 0 ? -d : d, a.size));
                    }
                    else
                    {
                        if(a.type != TYPE_UNSIGNED && as_signed(a) < 0) a.value = (uint64_t)-as_signed(a);
                        status = push(m, a);
                    }
                    break;
                case OP_NEG:
                    if((status = pop(m, &a)) != DWEXPR_OK) break;
                    if(a.type == TYPE_FLOAT)
                        status = push(m, float_entry(-float_of(a), a.size));
                    else
                    {
                        a.value = (uint64_t)-as_signed(a);
                        status  = push(m, a);
                    }
                    break;
                case OP_NOT:
                    if((status = pop(m, &a)) != DWEXPR_OK) break;
                    if(a.type == TYPE_FLOAT) return DWEXPR_UNSUPPORTED;
                    a.value = ~a.value;
                    status  = push(m, a);
                    break;
                case OP_PLUS_UCONST:
                {
                    uint64_t addend = dwreader_uleb(&r);
                    if(r.error) break;
                    if((status = pop(m, &a)) != DWEXPR_OK) break;
                    a.value += addend;
                    status = push(m, a);
                    break;
                }
                case OP_AND:
                case OP_DIV:
                case OP_MINUS:
                case OP_MOD:
                case OP_MUL:
                case OP_OR:
                case OP_PLUS:
                case OP_SHL:
                case OP_SHR:
                case OP_SHRA:
                case OP_XOR:
                case OP_EQ:
                case OP_GE:
                case OP_GT:
                case OP_LE:
                case OP_LT:
                case OP_NE:
                    status = binary(m, op);
                    break;
                case OP_SKIP:
                case OP_BRA:
                {
                    int64_t offset = dwreader_signed(&r, 2);
                    if(r.error) break;
                    if(op == OP_BRA)
                    {
                        if((status = pop(m, &a)) != DWEXPR_OK) break;
                        if(!(a.value & size_mask(a.size))) break;
                    }
                    int64_t target = (int64_t)(r.p - r.start) + offset;
                    if(target < 0 || target > (int64_t)size) return DWEXPR_MALFORMED;
                    r.p = r.start + target;
                    break;
                }
                case OP_REGX:
                {
                    uint64_t reg = dwreader_uleb(&r);
                    if(!r.error) set_current(m, (dwloc_piece){.kind = DWLOC_REGISTER, .value = reg});
                    break;
                }
                case OP_BREGX:
                {
                    uint64_t reg    = dwreader_uleb(&r);
                    int64_t  offset = dwreader_sleb(&r);
                    uint64_t value;
                    if(r.error) break;
                    if(reg > 0xFFFF) return DWEXPR_REGISTER;
                    if((status = read_register(ctx, (unsigned)reg, 8, &value)) == DWEXPR_OK)
                        status = push_generic(m, value + (uint64_t)offset);
                    break;
                }
                case OP_FBREG:
                {
                    int64_t  offset = dwreader_sleb(&r);
                    uint64_t base;
                    if(r.error) break;
                    if(!ctx->frame_base) return DWEXPR_UNSUPPORTED;
                    if(!ctx->frame_base(ctx->user, &base)) return DWEXPR_UNAVAILABLE;
                    status = push_generic(m, base + (uint64_t)offset);
                    break;
                }
                case OP_PIECE:
                {
                    uint64_t bytes = dwreader_uleb(&r);
                    if(r.error) break;
                    if(bytes > UINT64_MAX / 8) return DWEXPR_MALFORMED;
                    status = end_piece(m, bytes * 8, 0);
                    break;
                }
                case OP_BIT_PIECE:
                {
                    uint64_t bits   = dwreader_uleb(&r);
                    uint64_t offset = dwreader_uleb(&r);
                    if(!r.error) status = end_piece(m, bits, offset);
                    break;
                }
                case OP_NOP:
                case OP_GNU_UNINIT:
                    break;
                case OP_PUSH_OBJECT_ADDRESS:
                {
                    uint64_t address;
                    if(!ctx->object_address || !ctx->object_address(ctx->user, &address)) return DWEXPR_UNSUPPORTED;
                    status = push_generic(m, address);
                    break;
                }
                case OP_CALL2:
                case OP_CALL4:
                case OP_CALL_REF:
                {
                    uint64_t die = dwreader_unsigned(&r, op == OP_CALL2 ? 2 : op == OP_CALL4 ? 4 : ctx->offset_size);
                    const uint8_t *called;
                    size_t         called_size;
                    if(r.error) break;
                    if(calls >= CALLS_MAX) return DWEXPR_LIMIT;
                    if(!ctx->die_location ||
                       !ctx->die_location(ctx->user, die, op != OP_CALL_REF, &called, &called_size))
                        return DWEXPR_UNSUPPORTED;
                    status = run(m, called, called_size, calls + 1);
                    break;
                }
                case OP_FORM_TLS_ADDRESS:
                case OP_GNU_PUSH_TLS:
                {
                    uint64_t address;
                    if((status = pop(m, &a)) != DWEXPR_OK) break;
                    if(!ctx->tls_address || !ctx->tls_address(ctx->user, a.value, &address)) return DWEXPR_UNSUPPORTED;
                    status = push_generic(m, address);
                    break;
                }
                case OP_CALL_FRAME_CFA:
                {
                    uint64_t cfa;
                    if(!ctx->call_frame_cfa) return DWEXPR_UNSUPPORTED;
                    if(!ctx->call_frame_cfa(ctx->user, &cfa)) return DWEXPR_UNAVAILABLE;
                    status = push_generic(m, cfa);
                    break;
                }
                case OP_IMPLICIT_VALUE:
                {
                    uint64_t       length = dwreader_uleb(&r);
                    const uint8_t *bytes  = dwreader_skip(&r, length);
                    if(!r.error) set_current(m, (dwloc_piece){.kind = DWLOC_IMPLICIT, .bytes = bytes, .size = length});
                    break;
                }
                case OP_STACK_VALUE:
                    if(!m->depth) return DWEXPR_STACK;
                    a = m->stack[m->depth - 1];
                    set_current(m, (dwloc_piece){.kind = DWLOC_VALUE, .value = a.value, .size = a.size});
                    break;
                case OP_IMPLICIT_POINTER:
                case OP_GNU_IMPLICIT_PTR:
                {
                    uint64_t die    = dwreader_unsigned(&r, ctx->version == 2 ? ctx->address_size : ctx->offset_size);
                    int64_t  offset = dwreader_sleb(&r);
                    if(!r.error)
                        set_current(m, (dwloc_piece){.kind = DWLOC_IMPLICIT_POINTER, .value = die, .offset = offset});
                    break;
                }
                case OP_ADDRX:
                case OP_CONSTX:
                case OP_GNU_ADDR_INDEX:
                case OP_GNU_CONST_INDEX:
                {
                    uint64_t index = dwreader_uleb(&r), value;
                    if(r.error) break;
                    if(!ctx->debug_addr || !ctx->debug_addr(ctx->user, index, &value)) return DWEXPR_UNSUPPORTED;
                    // An address is moved with the image; a constant (a TLS offset) is not.
                    if(op == OP_ADDRX || op == OP_GNU_ADDR_INDEX) value += ctx->bias;
                    status = push_generic(m, value);
                    break;
                }
                case OP_ENTRY_VALUE:
                case OP_GNU_ENTRY_VALUE:
                    dwreader_skip(&r, dwreader_uleb(&r));
                    if(!r.error) m->unavailable = true;
                    break;
                case OP_GNU_PARAMETER_REF:
                    dwreader_skip(&r, 4);
                    if(!r.error) m->unavailable = true;
                    break;
                case OP_CONST_TYPE:
                case OP_GNU_CONST_TYPE:
                {
                    uint64_t       die = dwreader_uleb(&r);
                    uint8_t        n   = dwreader_u8(&r);
                    const uint8_t *bytes;
                    uint8_t        type, tsize;
                    uint64_t       value = 0;
                    if(r.error) break;
                    if(!(bytes = dwreader_skip(&r, n))) break;
                    if(n > 8) return DWEXPR_UNSUPPORTED;
                    if((status = type_of(m, die, &type, &tsize)) != DWEXPR_OK) break;
                    for(unsigned i = 0; i < n; i++) value |= (uint64_t)bytes[i] << (8 * i);
                    status = push(m, (entry){.value = value, .size = tsize, .type = type});
                    break;
                }
                case OP_REGVAL_TYPE:
                case OP_GNU_REGVAL_TYPE:
                {
                    uint64_t reg = dwreader_uleb(&r), die = dwreader_uleb(&r), value;
                    uint8_t  type, tsize;
                    if(r.error) break;
                    if(reg > 0xFFFF) return DWEXPR_REGISTER;
                    if((status = type_of(m, die, &type, &tsize)) != DWEXPR_OK) break;
                    if((status = read_register(ctx, (unsigned)reg, tsize, &value)) == DWEXPR_OK)
                        status = push(m, (entry){.value = value, .size = tsize, .type = type});
                    break;
                }
                case OP_CONVERT:
                case OP_GNU_CONVERT:
                case OP_REINTERPRET:
                {
                    uint64_t die = dwreader_uleb(&r);
                    if(!r.error) status = convert(m, die, op == OP_REINTERPRET);
                    break;
                }
                case OP_XDEREF:
                case OP_XDEREF_SIZE:
                case OP_XDEREF_TYPE:
                case OP_GNU_VARIABLE_VALUE:
                    // x86-64 has one address space; DEBUG has nothing to give them.
                    return DWEXPR_UNSUPPORTED;
                default:
                    return DWEXPR_MALFORMED;
            }
        if(r.error) return DWEXPR_MALFORMED;
        if(status != DWEXPR_OK) return status;
    }
    return DWEXPR_OK;
}

static dwexpr_status evaluate(const dwexpr_context *ctx, const uint8_t *expr, size_t size, const uint64_t *initial,
                              size_t initial_count, dwloc *result, machine *m)
{
    memset(m, 0, sizeof(*m));
    m->ctx    = ctx;
    m->result = result;
    memset(result, 0, sizeof(*result));
    if(ctx->address_size != 4 && ctx->address_size != 8) return DWEXPR_UNSUPPORTED;
    for(size_t i = 0; i < initial_count; i++)
    {
        dwexpr_status status = push_generic(m, initial[i]);
        if(status != DWEXPR_OK) return status;
    }

    dwexpr_status status = run(m, expr, size, 0);
    if(status != DWEXPR_OK) return status;

    if(result->count)
    {
        // A location after the last piece has no size; only an empty one is allowed.
        if(m->has_current || m->unavailable) return DWEXPR_MALFORMED;
        return DWEXPR_OK;
    }
    result->count = 1;
    if(m->unavailable)
        result->pieces[0] = (dwloc_piece){.kind = DWLOC_UNAVAILABLE};
    else if(m->has_current)
        result->pieces[0] = m->current;
    else if(m->depth)
        result->pieces[0] = (dwloc_piece){.kind = DWLOC_MEMORY, .value = m->stack[m->depth - 1].value};
    else
        result->pieces[0] = (dwloc_piece){.kind = DWLOC_EMPTY};
    return DWEXPR_OK;
}

dwexpr_status dwexpr_evaluate(const dwexpr_context *ctx, const uint8_t *expr, size_t size, const uint64_t *initial,
                              size_t initial_count, dwloc *result)
{
    machine m;
    return evaluate(ctx, expr, size, initial, initial_count, result, &m);
}

dwexpr_status dwexpr_value(const dwexpr_context *ctx, const uint8_t *expr, size_t size, const uint64_t *initial,
                           size_t initial_count, uint64_t *value)
{
    machine       m;
    dwloc         loc;
    dwexpr_status status = evaluate(ctx, expr, size, initial, initial_count, &loc, &m);
    if(status != DWEXPR_OK) return status;
    if(loc.count != 1) return DWEXPR_MALFORMED;
    switch(loc.pieces[0].kind)
    {
        case DWLOC_MEMORY:
        case DWLOC_VALUE:
            *value = loc.pieces[0].value;
            return DWEXPR_OK;
        case DWLOC_EMPTY:
            return DWEXPR_STACK;
        case DWLOC_UNAVAILABLE:
            return DWEXPR_UNAVAILABLE;
        default:
            return DWEXPR_MALFORMED;
    }
}

dwexpr_status dwexpr_frame_base(const dwexpr_context *ctx, const uint8_t *expr, size_t size, uint64_t *base)
{
    dwloc         loc;
    dwexpr_status status = dwexpr_evaluate(ctx, expr, size, NULL, 0, &loc);
    if(status != DWEXPR_OK) return status;
    if(loc.count != 1) return DWEXPR_MALFORMED;
    switch(loc.pieces[0].kind)
    {
        case DWLOC_REGISTER:
            if(loc.pieces[0].value > 0xFFFF) return DWEXPR_REGISTER;
            return read_register(ctx, (unsigned)loc.pieces[0].value, ctx->address_size, base);
        case DWLOC_MEMORY:
        case DWLOC_VALUE:
            *base = loc.pieces[0].value;
            return DWEXPR_OK;
        case DWLOC_EMPTY:
        case DWLOC_UNAVAILABLE:
            return DWEXPR_UNAVAILABLE;
        default:
            return DWEXPR_MALFORMED;
    }
}

// Copies bits bits from src at bit src_bit to dst at bit dst_bit, little-endian bit order.
static void copy_bits(uint8_t *dst, uint64_t dst_bit, const uint8_t *src, uint64_t src_bit, uint64_t bits)
{
    for(uint64_t i = 0; i < bits; i++)
    {
        uint64_t s = src_bit + i, d = dst_bit + i;
        if((src[s / 8] >> (s % 8)) & 1)
            dst[d / 8] |= (uint8_t)(1u << (d % 8));
        else
            dst[d / 8] &= (uint8_t)~(1u << (d % 8));
    }
}

#define PIECE_BYTES_MAX 64

// Reads the bytes of a piece's source that bits [bit_offset, bit_offset + bits) fall in.
static dwexpr_status piece_source(const dwexpr_context *ctx, const dwloc_piece *piece, uint64_t bits, uint8_t *buffer,
                                  uint64_t *first_bit)
{
    uint64_t start = piece->bit_offset / 8, end = (piece->bit_offset + bits + 7) / 8;
    *first_bit = piece->bit_offset % 8;
    memset(buffer, 0, PIECE_BYTES_MAX);
    switch(piece->kind)
    {
        case DWLOC_MEMORY:
            if(end - start > PIECE_BYTES_MAX) return DWEXPR_LIMIT;
            if(!ctx->read_memory) return DWEXPR_UNSUPPORTED;
            if(!ctx->read_memory(ctx->user, piece->value + start, buffer, (size_t)(end - start))) return DWEXPR_MEMORY;
            return DWEXPR_OK;
        case DWLOC_REGISTER:
        {
            uint8_t reg[PIECE_BYTES_MAX] = {0};
            if(end > 16 || piece->value > 0xFFFF) return DWEXPR_REGISTER;
            if(!ctx->read_register) return DWEXPR_UNSUPPORTED;
            if(!ctx->read_register(ctx->user, (unsigned)piece->value, reg, (size_t)end)) return DWEXPR_REGISTER;
            memcpy(buffer, reg + start, (size_t)(end - start));
            return DWEXPR_OK;
        }
        case DWLOC_VALUE:
            for(uint64_t i = start; i < end && i < 8; i++) buffer[i - start] = (uint8_t)(piece->value >> (8 * i));
            return DWEXPR_OK;
        case DWLOC_IMPLICIT:
            if(end - start > PIECE_BYTES_MAX) return DWEXPR_LIMIT;
            for(uint64_t i = start; i < end && i < piece->size; i++) buffer[i - start] = piece->bytes[i];
            return DWEXPR_OK;
        default:
            return DWEXPR_UNAVAILABLE;
    }
}

// Calls back for each chunk of the pieces: a piece's bits from bit_offset, and where they are in the object.
typedef dwexpr_status (*piece_fn)(const dwexpr_context *ctx, const dwloc_piece *part, uint64_t bits, uint8_t *object,
                                  uint64_t object_bit);

static dwexpr_status for_each_chunk(const dwexpr_context *ctx, const dwloc *loc, uint8_t *object, size_t size,
                                    piece_fn fn)
{
    uint64_t at = 0, total = (uint64_t)size * 8;
    for(size_t i = 0; i < loc->count && at < total; i++)
    {
        const dwloc_piece *piece = &loc->pieces[i];
        uint64_t           bits  = piece->bit_size ? piece->bit_size : total;
        if(bits > total - at) bits = total - at;
        // Large objects go through in chunks that fit the buffers, each from where the last ended.
        for(uint64_t done = 0; done < bits;)
        {
            uint64_t    chunk    = bits - done > (PIECE_BYTES_MAX - 1) * 8 ? (PIECE_BYTES_MAX - 1) * 8 : bits - done;
            dwloc_piece part     = *piece;
            part.bit_offset      = piece->bit_offset + done;
            dwexpr_status status = fn(ctx, &part, chunk, object, at + done);
            if(status != DWEXPR_OK) return status;
            done += chunk;
        }
        at += bits;
    }
    return DWEXPR_OK;
}

static dwexpr_status read_chunk(const dwexpr_context *ctx, const dwloc_piece *part, uint64_t bits, uint8_t *object,
                                uint64_t object_bit)
{
    uint8_t       source[PIECE_BYTES_MAX];
    uint64_t      first;
    dwexpr_status status = piece_source(ctx, part, bits, source, &first);
    if(status == DWEXPR_OK) copy_bits(object, object_bit, source, first, bits);
    return status;
}

static dwexpr_status write_chunk(const dwexpr_context *ctx, const dwloc_piece *part, uint64_t bits, uint8_t *object,
                                 uint64_t object_bit)
{
    uint8_t       target[PIECE_BYTES_MAX];
    uint64_t      first, start = part->bit_offset / 8, end = (part->bit_offset + bits + 7) / 8;
    dwexpr_status status;
    if(part->kind != DWLOC_MEMORY && part->kind != DWLOC_REGISTER) return DWEXPR_UNAVAILABLE;
    // Whole bytes need not be read first; the bits around a partial one do.
    if(first = part->bit_offset % 8, first || bits % 8 || part->kind == DWLOC_REGISTER)
    {
        if((status = piece_source(ctx, part, bits, target, &first)) != DWEXPR_OK) return status;
    }
    copy_bits(target, first, object, object_bit, bits);
    if(part->kind == DWLOC_MEMORY)
    {
        if(!ctx->write_memory) return DWEXPR_UNSUPPORTED;
        return ctx->write_memory(ctx->user, part->value + start, target, (size_t)(end - start)) ? DWEXPR_OK
                                                                                                : DWEXPR_MEMORY;
    }
    uint8_t reg[16] = {0};
    if(!ctx->write_register || !ctx->read_register) return DWEXPR_UNSUPPORTED;
    if(!ctx->read_register(ctx->user, (unsigned)part->value, reg, (size_t)end)) return DWEXPR_REGISTER;
    memcpy(reg + start, target, (size_t)(end - start));
    return ctx->write_register(ctx->user, (unsigned)part->value, reg, (size_t)end) ? DWEXPR_OK : DWEXPR_REGISTER;
}

dwexpr_status dwloc_read(const dwexpr_context *ctx, const dwloc *loc, void *buffer, size_t size)
{
    memset(buffer, 0, size);
    return for_each_chunk(ctx, loc, buffer, size, read_chunk);
}

dwexpr_status dwloc_write(const dwexpr_context *ctx, const dwloc *loc, const void *buffer, size_t size)
{ return for_each_chunk(ctx, loc, (uint8_t *)buffer, size, write_chunk); }

// DWARF 5's location list entries (table 7.10).
enum
{
    LLE_END_OF_LIST      = 0x00,
    LLE_BASE_ADDRESSX    = 0x01,
    LLE_STARTX_ENDX      = 0x02,
    LLE_STARTX_LENGTH    = 0x03,
    LLE_OFFSET_PAIR      = 0x04,
    LLE_DEFAULT_LOCATION = 0x05,
    LLE_BASE_ADDRESS     = 0x06,
    LLE_START_END        = 0x07,
    LLE_START_LENGTH     = 0x08,
    LLE_GNU_VIEW_PAIR    = 0x09,
};

static bool list_address(dwloclist_context *ctx, uint64_t index, uint64_t *value)
{ return ctx->debug_addr && ctx->debug_addr(ctx->user, index, value); }

dwexpr_status dwloclist_next(dwloclist_context *ctx, uint64_t *offset, dwloclist_entry *entry, bool *done)
{
    dwreader r;
    unsigned asize = ctx->address_size;
    *done          = false;
    memset(entry, 0, sizeof(*entry));
    if(*offset >= ctx->size || (asize != 4 && asize != 8)) return DWEXPR_MALFORMED;
    dwreader_init(&r, ctx->data, ctx->size);
    r.p = ctx->data + *offset;

    for(;;)
    {
        uint64_t begin = 0, end = 0, length;
        if(ctx->version < 5)
        {
            begin = dwreader_unsigned(&r, asize);
            end   = dwreader_unsigned(&r, asize);
            if(r.error) return DWEXPR_MALFORMED;
            if(!begin && !end)
            {
                *offset = dwreader_offset(&r);
                *done   = true;
                return DWEXPR_OK;
            }
            if(begin == size_mask(asize))
            {
                ctx->base = end;
                continue;
            }
            begin += ctx->base;
            end += ctx->base;
            length = dwreader_u16(&r);
        }
        else
        {
            uint8_t  kind = dwreader_u8(&r);
            uint64_t index, other;
            switch(kind)
            {
                case LLE_END_OF_LIST:
                    if(r.error) return DWEXPR_MALFORMED;
                    *offset = dwreader_offset(&r);
                    *done   = true;
                    return DWEXPR_OK;
                case LLE_BASE_ADDRESSX:
                    index = dwreader_uleb(&r);
                    if(r.error) return DWEXPR_MALFORMED;
                    if(!list_address(ctx, index, &ctx->base)) return DWEXPR_UNSUPPORTED;
                    continue;
                case LLE_BASE_ADDRESS:
                    ctx->base = dwreader_unsigned(&r, asize);
                    if(r.error) return DWEXPR_MALFORMED;
                    continue;
                case LLE_GNU_VIEW_PAIR:
                    dwreader_uleb(&r);
                    dwreader_uleb(&r);
                    if(r.error) return DWEXPR_MALFORMED;
                    continue;
                case LLE_STARTX_ENDX:
                    index = dwreader_uleb(&r);
                    other = dwreader_uleb(&r);
                    if(r.error) return DWEXPR_MALFORMED;
                    if(!list_address(ctx, index, &begin) || !list_address(ctx, other, &end)) return DWEXPR_UNSUPPORTED;
                    break;
                case LLE_STARTX_LENGTH:
                    index = dwreader_uleb(&r);
                    other = dwreader_uleb(&r);
                    if(r.error) return DWEXPR_MALFORMED;
                    if(!list_address(ctx, index, &begin)) return DWEXPR_UNSUPPORTED;
                    end = begin + other;
                    break;
                case LLE_OFFSET_PAIR:
                    begin = ctx->base + dwreader_uleb(&r);
                    end   = ctx->base + dwreader_uleb(&r);
                    break;
                case LLE_DEFAULT_LOCATION:
                    entry->is_default = true;
                    break;
                case LLE_START_END:
                    begin = dwreader_unsigned(&r, asize);
                    end   = dwreader_unsigned(&r, asize);
                    break;
                case LLE_START_LENGTH:
                    begin = dwreader_unsigned(&r, asize);
                    end   = begin + dwreader_uleb(&r);
                    break;
                default:
                    return DWEXPR_MALFORMED;
            }
            length = dwreader_uleb(&r);
        }
        entry->expr = dwreader_skip(&r, length);
        if(r.error) return DWEXPR_MALFORMED;
        entry->size = (size_t)length;
        if(!entry->is_default)
        {
            entry->begin = (begin & size_mask(asize)) + ctx->bias;
            entry->end   = (end & size_mask(asize)) + ctx->bias;
        }
        *offset = dwreader_offset(&r);
        return DWEXPR_OK;
    }
}

dwexpr_status dwloclist_find(const dwloclist_context *ctx, uint64_t offset, uint64_t pc, const uint8_t **expr,
                             size_t *size)
{
    dwloclist_context list = *ctx;
    dwloclist_entry   entry, fallback   = {0};
    bool              done, has_default = false;
    for(unsigned n = 0; n < 1000000; n++)
    {
        dwexpr_status status = dwloclist_next(&list, &offset, &entry, &done);
        if(status != DWEXPR_OK) return status;
        if(done) break;
        if(entry.is_default)
        {
            fallback    = entry;
            has_default = true;
        }
        else if(pc >= entry.begin && pc < entry.end)
        {
            *expr = entry.expr;
            *size = entry.size;
            return DWEXPR_OK;
        }
    }
    if(!has_default) return DWEXPR_UNAVAILABLE;
    *expr = fallback.expr;
    *size = fallback.size;
    return DWEXPR_OK;
}

dwexpr_status dwloclists_offset(const uint8_t *data, size_t size, uint64_t loclists_base, uint64_t index,
                                uint8_t offset_size, uint64_t *offset)
{
    dwreader r;
    if(offset_size != 4 && offset_size != 8) return DWEXPR_MALFORMED;
    if(loclists_base > size || index > (size - loclists_base) / offset_size) return DWEXPR_MALFORMED;
    dwreader_init(&r, data, size);
    r.p     = data + loclists_base + index * offset_size;
    *offset = loclists_base + dwreader_unsigned(&r, offset_size);
    return r.error ? DWEXPR_MALFORMED : DWEXPR_OK;
}