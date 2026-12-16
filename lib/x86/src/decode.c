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
 * @file decode.c
 * @brief Decoding x86 instructions to DEBUG's text.
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <x86/x86.h>

#include "tables.h"

/** What decoding has found so far. */
typedef struct
{
    const uint8_t *code;
    size_t         size, at;
    int            mode;
    bool           failed;

    // Prefixes.
    uint8_t rex;
    bool    rex2;        ///< APX's REX2 came: rex has its W, R3, X3 and B3.
    bool    rex2_map1;   ///< REX2.M0: the opcode is in the 0F map.
    bool    r4, x4, b4;  ///< APX's fifth bits of ModRM.reg, the index and ModRM.rm or the base.
    bool    operand_prefix, address_prefix, lock, rep, repne;
    int     segment;  ///< -1 for none.

    int opsize, address_size;  ///< 16, 32 or 64.

    bool    has_modrm;
    uint8_t modrm, sib;
    bool    has_sib;
    int     displacement_size;
    int64_t displacement;

    bool vex;      ///< A VEX prefix came, with these.
    int  vex_map;  ///< 1: 0F, 2: 0F 38, 3: 0F 3A.
    int  vvvv;     ///< VEX.vvvv's register.
    bool vex_l;    ///< VEX.L: 256-bit vectors.
    bool vex_w;    ///< VEX.W, which outside 64-bit code chooses forms without making operands 64-bit.
    int  vex_pp;   ///< VEX.pp: 0 none, 1 66, 2 F3, 3 F2, kept after choosing the form clears the prefixes.
    int  vsib;     ///< While a VSIB operand is written: its index vector's bytes, 16 or 32.

    // EVEX (AVX-512), with the VEX fields above.
    bool    evex;
    int     vl;         ///< Vector length in bytes, 16, 32 or 64, once ModRM is known.
    int     ll;         ///< EVEX.L'L: the vector length, or the rounding with EVEX.b between registers.
    bool    evex_b;     ///< Broadcast from memory, or rounding or SAE between registers.
    bool    evex_z;     ///< Zeroing masking.
    int     aaa;        ///< The opmask register, 0 for none.
    bool    high_reg;   ///< EVEX.R': ModRM.reg's vector register is 16 higher.
    bool    high_rm;    ///< EVEX.X: ModRM.rm's vector register is 16 higher, between registers.
    int     broadcast;  ///< The element size broadcast from memory (flags b2, b4, b8, bw), 0 when it cannot be.
    int     disp8;      ///< EVEX's disp8*N: N, once the memory operand's size is known.
    int     element;    ///< N when it is the element's size rather than the memory operand's (flags e1 to e8).
    bool    vsib_high;  ///< EVEX.V', which for VSIB is the index's fifth bit.
    bool    vvvv_bit3;  ///< Outside 64-bit code: vvvv's ignored high bit, which must still be clear when it is unused.
    bool    apx;        ///< EVEX map 4, with its P1 and P2 (ND, V4, NF and the condition).
    uint8_t p1, p2;

    uint64_t next_ip;  ///< Where the next instruction starts, once the length is known: RIP-relative operands and
                       ///< relative targets count from there.
} decoder;

static uint8_t next(decoder *d)
{
    if(d->at >= d->size || d->at >= X86_MAX_LENGTH)
    {
        d->failed = true;
        return 0;
    }

    return d->code[d->at++];
}

static uint64_t next_n(decoder *d, int bytes)
{
    uint64_t v = 0;

    for(int i = 0; i < bytes; i++) v |= (uint64_t)next(d) << (8 * i);

    return v;
}

static int64_t sign_extend(uint64_t value, int bytes)
{
    if(bytes >= 8) return (int64_t)value;

    uint64_t sign = 1ULL << (bytes * 8 - 1);

    return (int64_t)((value ^ sign) - sign);
}

// ----- Registers

static const char *const reg8[]     = {"AL", "CL", "DL", "BL", "AH", "CH", "DH", "BH"};
// R16 to R31 are APX's.
static const char *const reg8_rex[] = {"AL",   "CL",   "DL",   "BL",   "SPL",  "BPL",  "SIL",  "DIL",
                                       "R8B",  "R9B",  "R10B", "R11B", "R12B", "R13B", "R14B", "R15B",
                                       "R16B", "R17B", "R18B", "R19B", "R20B", "R21B", "R22B", "R23B",
                                       "R24B", "R25B", "R26B", "R27B", "R28B", "R29B", "R30B", "R31B"};
static const char *const reg16[]    = {"AX",   "CX",   "DX",   "BX",   "SP",   "BP",   "SI",   "DI",
                                       "R8W",  "R9W",  "R10W", "R11W", "R12W", "R13W", "R14W", "R15W",
                                       "R16W", "R17W", "R18W", "R19W", "R20W", "R21W", "R22W", "R23W",
                                       "R24W", "R25W", "R26W", "R27W", "R28W", "R29W", "R30W", "R31W"};
static const char *const reg32[]    = {"EAX",  "ECX",  "EDX",  "EBX",  "ESP",  "EBP",  "ESI",  "EDI",
                                       "R8D",  "R9D",  "R10D", "R11D", "R12D", "R13D", "R14D", "R15D",
                                       "R16D", "R17D", "R18D", "R19D", "R20D", "R21D", "R22D", "R23D",
                                       "R24D", "R25D", "R26D", "R27D", "R28D", "R29D", "R30D", "R31D"};
static const char *const reg64[]    = {"RAX", "RCX", "RDX", "RBX", "RSP", "RBP", "RSI", "RDI", "R8",  "R9",  "R10",
                                       "R11", "R12", "R13", "R14", "R15", "R16", "R17", "R18", "R19", "R20", "R21",
                                       "R22", "R23", "R24", "R25", "R26", "R27", "R28", "R29", "R30", "R31"};
static const char *const segments[] = {"ES", "CS", "SS", "DS", "FS", "GS", "?S", "?S"};

static const char *gpr(const decoder *d, int number, int size)
{
    switch(size)
    {
        case 1:
            return d->rex || d->rex2 || d->evex ? reg8_rex[number & 31] : reg8[number & 7];
        case 2:
            return reg16[number & 31];
        case 4:
            return reg32[number & 31];
        default:
            return reg64[number & 31];
    }
}

/** A vector register: XMM, or YMM for 32 bytes. */
static const char *vector_name(int bytes) { return bytes == 64 ? "ZMM" : bytes == 32 ? "YMM" : "XMM"; }

/** ModRM.reg's and ModRM.rm's vector registers, which EVEX numbers up to 31. */
static int vector_reg(const decoder *d) { return (d->modrm >> 3 & 7) | (d->rex & 4 ? 8 : 0) | (d->high_reg ? 16 : 0); }

static int vector_rm(const decoder *d) { return (d->modrm & 7) | (d->rex & 1 ? 8 : 0) | (d->high_rm ? 16 : 0); }

// ----- Text

typedef struct
{
    char  *text;
    size_t size, length;
} out_text;

static void put(out_text *o, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void put(out_text *o, const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);

    int n = vsnprintf(o->text + o->length, o->size - o->length, format, arguments);

    va_end(arguments);

    if(n > 0) o->length = o->length + (size_t)n < o->size ? o->length + (size_t)n : o->size - 1;
}

static void hex(out_text *o, uint64_t value, int digits) { put(o, "%0*llX", digits, (unsigned long long)value); }

// ----- Sizes

/** The bytes of an operand size letter. */
static int size_of(const decoder *d, const char *letters)
{
    if(!strcmp(letters, "b")) return 1;
    if(!strcmp(letters, "w")) return 2;
    if(!strcmp(letters, "d") || !strcmp(letters, "ss")) return 4;
    if(!strcmp(letters, "q") || !strcmp(letters, "sd")) return 8;
    int vl = d->evex ? d->vl : d->vex_l ? 32 : 16;

    if(!strcmp(letters, "x")) return vl;
    if(!strcmp(letters, "xq")) return d->vex_w ? vl : vl / 2 < 16 ? 16 : vl / 2;
    if(!strcmp(letters, "x2")) return vl / 2;
    if(!strcmp(letters, "xd")) return vl == 16 ? 8 : vl;  // VMOVDDUP's memory: a qword, or the vector.
    if(!strcmp(letters, "x4")) return vl / 4;
    if(!strcmp(letters, "x8")) return vl / 8;
    if(!strcmp(letters, "k")) return d->vex_pp == 1 ? (d->vex_w ? 4 : 1) : (d->vex_w ? 8 : 2);
    if(!strcmp(letters, "dq")) return 16;
    if(!strcmp(letters, "qq")) return 32;
    if(!strcmp(letters, "db")) return 1;  // A 32-bit register, or a byte of memory.
    if(!strcmp(letters, "dw")) return 2;
    if(!strcmp(letters, "t")) return 10;
    if(!strcmp(letters, "v")) return d->opsize / 8;
    if(!strcmp(letters, "z")) return d->opsize == 16 ? 2 : 4;
    if(!strcmp(letters, "y")) return d->opsize == 64 ? 8 : 4;
    if(!strcmp(letters, "p")) return d->opsize == 16 ? 4 : d->opsize == 32 ? 6 : 10;

    return 0;
}

static const char *size_name(int bytes)
{
    switch(bytes)
    {
        case 1:
            return "BYTE PTR ";
        case 2:
            return "WORD PTR ";
        case 4:
            return "DWORD PTR ";
        case 6:
            return "FWORD PTR ";
        case 8:
            return "QWORD PTR ";
        case 10:
            return "TBYTE PTR ";
        case 16:
            return "XMMWORD PTR ";
        case 32:
            return "YMMWORD PTR ";
        default:
            return "";
    }
}

// ----- ModRM

static void read_modrm(decoder *d)
{
    if(d->has_modrm) return;

    d->has_modrm = true;
    d->modrm     = next(d);

    int mod = d->modrm >> 6, rm = d->modrm & 7;

    if(mod == 3) return;

    if(d->address_size == 16)
    {
        if(mod == 1)
            d->displacement_size = 1;
        else if(mod == 2 || (mod == 0 && rm == 6))
            d->displacement_size = 2;
    }
    else
    {
        if(rm == 4)
        {
            d->has_sib = true;
            d->sib     = next(d);
        }

        if(mod == 1)
            d->displacement_size = 1;
        else if(mod == 2 || (mod == 0 && rm == 5) || (mod == 0 && d->has_sib && (d->sib & 7) == 5))
            d->displacement_size = 4;
    }

    if(d->displacement_size) d->displacement = sign_extend(next_n(d, d->displacement_size), d->displacement_size);
}

/** ModRM's general registers, with APX's fifth bits (REX2.R4 and B4, EVEX.R' and B4). */
static int modrm_reg(const decoder *d) { return (d->modrm >> 3 & 7) | (d->rex & 4 ? 8 : 0) | (d->r4 ? 16 : 0); }

static int modrm_rm(const decoder *d) { return (d->modrm & 7) | (d->rex & 1 ? 8 : 0) | (d->b4 ? 16 : 0); }

static void put_displacement(out_text *o, int64_t value, int size, bool alone)
{
    int digits = size == 1 ? 2 : size == 2 ? 4 : 8;

    if(alone)
        hex(o, (uint64_t)value & (size == 2 ? 0xFFFF : 0xFFFFFFFFu), digits);
    else if(value < 0)
    {
        put(o, "-");
        hex(o, (uint64_t)(-value), digits);
    }
    else
    {
        put(o, "+");
        hex(o, (uint64_t)value, digits);
    }
}

/** The memory operand of the ModRM byte, with its size when @p show_size. */
static void put_memory(decoder *d, out_text *o, int bytes, bool show_size, x86_instruction *out)
{
    static const char *const base16[]        = {"BX+SI", "BX+DI", "BP+SI", "BP+DI", "SI", "DI", "BP", "BX"};
    static const int8_t      base16_reg[][2] = {
        {3,  6},
        {3,  7},
        {5,  6},
        {5,  7},
        {6, -1},
        {7, -1},
        {5, -1},
        {3, -1}
    };
    int         mod = d->modrm >> 6, rm = d->modrm & 7;
    x86_memory *m = &out->memory;

    // EVEX's disp8 counts in units of the memory operand's size, or of the element broadcast.
    if(d->evex && !d->apx && d->displacement_size == 1 && !d->disp8)
    {
        d->disp8 = d->element ? d->element : bytes ? bytes : 1;
        d->displacement *= d->disp8;
    }

    m->present      = true;
    m->size         = (uint8_t)bytes;
    m->base         = -1;
    m->index        = -1;
    m->scale        = 1;
    m->segment      = (int8_t)d->segment;
    m->displacement = d->displacement;

    if(show_size) put(o, "%s", size_name(bytes));
    if(d->segment >= 0) put(o, "%s:", segments[d->segment]);

    put(o, "[");

    if(d->address_size == 16)
    {
        if(mod == 0 && rm == 6)
            put_displacement(o, d->displacement, 2, true);
        else
        {
            put(o, "%s", base16[rm]);
            m->base  = base16_reg[rm][0];
            m->index = base16_reg[rm][1];

            if(d->displacement_size) put_displacement(o, d->displacement, d->displacement_size, false);
        }

        put(o, "]");
        return;
    }

    const char *const *names = d->address_size == 64 ? reg64 : reg32;

    if(!d->has_sib && mod == 0 && rm == 5)
    {
        if(d->mode == 64)
        {
            // RIP-relative: the address itself.
            uint64_t address = d->next_ip + (uint64_t)d->displacement;

            if(d->address_size == 32) address &= 0xFFFFFFFF;

            m->rip     = true;
            m->address = address;
            hex(o, address, d->address_size == 64 ? 16 : 8);
        }
        else
            put_displacement(o, d->displacement, 4, true);

        put(o, "]");
        return;
    }

    bool written = false;

    if(d->has_sib)
    {
        int base  = (d->sib & 7) | (d->rex & 1 ? 8 : 0) | (d->b4 ? 16 : 0),
            index = (d->sib >> 3 & 7) | (d->rex & 2 ? 8 : 0) | (d->x4 && !d->vsib ? 16 : 0);
        int scale = 1 << (d->sib >> 6);

        if(!(mod == 0 && (d->sib & 7) == 5))
        {
            put(o, "%s", names[base]);
            m->base = (int8_t)base;
            written = true;
        }

        // EVEX.V' is the VSIB index's fifth bit.
        if(d->vsib && d->evex && d->vsib_high) index |= 16;

        if(d->vsib)
        {
            // VSIB: the index is a vector of them, and is always there.
            put(o, "%s%s%d", written ? "+" : "", vector_name(d->vsib), index);
            m->present = false;

            if(scale > 1) put(o, "*%d", scale);

            written = true;
        }
        else if(index != 4)
        {
            put(o, "%s%s", written ? "+" : "", names[index]);
            m->index = (int8_t)index;
            m->scale = (uint8_t)scale;

            if(scale > 1) put(o, "*%d", scale);

            written = true;
        }
    }
    else
    {
        put(o, "%s", names[modrm_rm(d)]);
        m->base = (int8_t)modrm_rm(d);
        written = true;
    }

    if(d->displacement_size || !written)
        put_displacement(o, d->displacement, d->displacement_size ? d->displacement_size : 4, !written);

    put(o, "]");
}

// ----- Entries

typedef struct
{
    char name[48];
    char operands[48];
    char flags[32];
} entry;

/** Splits "NAME|OPERANDS|FLAGS"; a member without operands takes @p inherit's. */
static void split(const char *text, const entry *inherit, entry *e)
{
    const char *bar = strchr(text, '|');

    memset(e, 0, sizeof(*e));

    if(!bar)
    {
        snprintf(e->name, sizeof(e->name), "%s", text);

        if(inherit)
        {
            memcpy(e->operands, inherit->operands, sizeof(e->operands));
            memcpy(e->flags, inherit->flags, sizeof(e->flags));
        }

        return;
    }

    snprintf(e->name, sizeof(e->name), "%.*s", (int)(bar - text), text);

    const char *second = strchr(bar + 1, '|');

    if(second)
    {
        snprintf(e->operands, sizeof(e->operands), "%.*s", (int)(second - bar - 1), bar + 1);
        snprintf(e->flags, sizeof(e->flags), "%s", second + 1);
    }
    else
        snprintf(e->operands, sizeof(e->operands), "%s", bar + 1);

    // A group member with only a name and flags keeps the group's operands.
    if(inherit && !e->operands[0] && bar[1] == '|') memcpy(e->operands, inherit->operands, sizeof(e->operands));
}

/** Chooses among "A/B/C" by @p index (0, 1, 2); two choices serve 64 with the second. */
static void choose(char *name, int index)
{
    char    *parts[3];
    unsigned count = 0;
    char     copy[48];

    snprintf(copy, sizeof(copy), "%s", name);

    for(char *p = copy; p && count < 3;)
    {
        parts[count++] = p;
        p              = strchr(p, '/');

        if(p) *p++ = '\0';
    }

    if(count < 2) return;

    snprintf(name, 32, "%s", parts[index < (int)count ? index : (int)count - 1]);
}

/** The SSE form for the prefixes: F3 or F2 when there is one, else 66 when there is one, else none. */
static const char *sse_form(decoder *d, unsigned index)
{
    const x86_sse *s = &x86_sse_forms[index];

    // VEX's and EVEX's pp is part of the opcode: its form or none. Map 4's 66 is the operand size of v16 forms.
    if(d->vex)
    {
        d->operand_prefix = d->rep = d->repne = false;
        return s->forms[d->vex_pp];
    }

    // An MMX or SSE opcode has no form for an F3 or F2 prefix it does not list.
    if(s->forms[1] && ((d->rep && !s->forms[2]) || (d->repne && !s->forms[3]))) return NULL;

    if(d->rep && s->forms[2])
    {
        d->rep = false;
        return s->forms[2];
    }

    if(d->repne && s->forms[3])
    {
        d->repne = false;
        return s->forms[3];
    }

    if(d->operand_prefix && s->forms[1])
    {
        // The 66 prefix chooses the form; it is no operand size.
        d->operand_prefix = false;
        d->opsize         = d->rex & 8 ? 64 : 32;
        return s->forms[1];
    }

    return s->forms[0];
}

// ----- Operands

static bool needs_modrm(const char *operands)
{
    static const char *const fixed[] = {"ES", "CS", "SS",  "DS", "FS", "GS",  "CL",
                                        "DX", "ST", "STi", "AL", "AX", "XMM0"};
    char                     copy[48];

    snprintf(copy, sizeof(copy), "%s", operands);

    for(char *token = strtok(copy, ","); token; token = strtok(NULL, ","))
    {
        bool is_fixed = false;

        if(!strncmp(token, "FAR ", 4)) token += 4;

        for(unsigned i = 0; i < sizeof(fixed) / sizeof(fixed[0]); i++)
            if(!strcmp(token, fixed[i])) is_fixed = true;

        if(!is_fixed && strchr("EGMRSCDVWUPQNKTYX", token[0])) return true;
    }

    return false;
}

/** Whether an operand must be in memory (M), not a register. */
static bool memory_only(const char *operands)
{
    char copy[48];

    snprintf(copy, sizeof(copy), "%s", operands);

    for(char *token = strtok(copy, ","); token; token = strtok(NULL, ","))
    {
        if(!strncmp(token, "FAR ", 4)) token += 4;
        if(token[0] == 'M' || token[0] == 'K' || token[0] == 'Y') return true;
    }

    return false;
}

/** The register operand's size in bytes, or 0 when the operand is no register. */
static int register_size(decoder *d, const char *op)
{
    char kind = op[0];

    if(kind == 'G' || kind == 'R' || kind == 'Z') return size_of(d, op + 1);
    if(kind == 'E' && (d->modrm >> 6) == 3) return size_of(d, op + 1);
    if(kind == 'V' || kind == 'U' || kind == 'H' || kind == 'L')
        return kind == 'H' && op[1] == 'm' ? 16 : size_of(d, op + 1);
    if(kind == 'W' && (d->modrm >> 6) == 3) return size_of(d, op + 1);
    if(kind == 'B') return size_of(d, op + 1);
    if(kind == 'P' || kind == 'N') return 8;
    if(kind == 'Q' && (d->modrm >> 6) == 3) return 8;
    if(!strcmp(op, "AL") || !strcmp(op, "CL")) return 1;
    if(!strcmp(op, "AX") || !strcmp(op, "DX")) return 2;
    if(!strcmp(op, "rAX")) return d->opsize / 8;
    if(!strcmp(op, "eAX")) return d->opsize == 16 ? 2 : 4;

    return 0;
}

static void put_operand(decoder *d, out_text *o, const char *op, int other_size, x86_instruction *out)
{
    char kind = op[0];

    // A far pointer in memory: FAR says what it is, without a size.
    if(!strncmp(op, "FAR ", 4))
    {
        put(o, "FAR ");
        put_memory(d, o, size_of(d, op + 5), false, out);
        return;
    }

    const char *size  = op + 1;
    int         bytes = size_of(d, size);
    int         mode  = d->mode;

    // Named registers and numbers are written as they are.
    static const char *const fixed[] = {"AL", "AX", "CL", "DX", "ES", "CS", "SS", "DS", "FS", "GS", "ST", "1", "3"};

    for(unsigned i = 0; i < sizeof(fixed) / sizeof(fixed[0]); i++)
        if(!strcmp(op, fixed[i]))
        {
            put(o, "%s", op);
            return;
        }

    if(!strcmp(op, "STi"))
    {
        put(o, "ST(%d)", d->modrm & 7);
        return;
    }

    switch(kind)
    {
        case 'E':
        case 'W':
        case 'Q':
            if((d->modrm >> 6) == 3)
            {
                if(kind == 'E')
                    put(o, "%s", gpr(d, modrm_rm(d), !strcmp(size, "db") || !strcmp(size, "dw") ? 4 : bytes));
                else if(kind == 'W')
                    put(o, "%s%d", vector_name(bytes), vector_rm(d));
                else
                    put(o, "MM%d", d->modrm & 7);

                return;
            }

            // EVEX.b: one element broadcast to every one of the operand's.
            if(d->evex && !d->apx && d->evex_b)
            {
                if(kind != 'W' || !d->broadcast)
                {
                    d->failed = true;
                    return;
                }

                put_memory(d, o, d->broadcast, true, out);
                put(o, "{1TO%d}", bytes / d->broadcast);
                return;
            }

            put_memory(d, o, bytes, bytes != other_size, out);
            return;
        case 'M':
            if(d->evex && !d->apx && d->evex_b) d->failed = true;

            put_memory(d, o, bytes, bytes && bytes != other_size, out);
            return;
        case 'T':
        {
            // AMX tiles: in ModRM.reg (Tr), ModRM.rm between registers (Tm) or VEX.vvvv (Th); there are eight.
            // APX's R4 and B4 are for general registers.
            int number = op[1] == 'r' ? modrm_reg(d) & 15 : op[1] == 'm' ? modrm_rm(d) & 15 : d->vvvv;

            if(number > 7 || (op[1] == 'm' && (d->modrm >> 6) != 3)) d->failed = true;

            put(o, "TMM%d", number & 7);
            return;
        }
        case 'X':
        {
            if(!strcmp(op, "XMM0"))
            {
                put(o, "XMM0");
                return;
            }

            // AVX-512's opmask registers K0 to K7: in ModRM.reg (Xr), VEX.vvvv (Xh) or ModRM.rm (Xm), which with a
            // size after it may also be memory of that size (KMOV).
            // Xp: a pair of them in ModRM.reg, the even one named (VP2INTERSECT).
            int number = op[1] == 'r'   ? modrm_reg(d) & 15
                         : op[1] == 'p' ? modrm_reg(d) & 14
                         : op[1] == 'h' ? d->vvvv
                                        : modrm_rm(d) & 15;

            if(op[1] == 'm' && (d->modrm >> 6) != 3)
            {
                if(!op[2]) d->failed = true;

                put_memory(d, o, size_of(d, op + 2), true, out);
                return;
            }

            if(number > 7) d->failed = true;

            put(o, "K%d", number & 7);
            return;
        }
        case 'Y':
            // Memory with a SIB byte, which AMX's tile loads and stores take.
            if(!d->has_sib)
            {
                d->failed = true;
                return;
            }

            put_memory(d, o, 0, false, out);
            return;
        case 'K':
            // VSIB memory, with dword (Kd) or qword (Kq) indices: the elements are dwords without VEX.W, qwords with
            // it, and dword indices of qwords fill only an XMM register.
            if(!d->has_sib || d->address_size == 16 || (d->evex && !d->apx && d->evex_b))
            {
                d->failed = true;
                return;
            }

            // Dword indices of qwords fill half the vector.
            int full = d->evex ? d->vl : d->vex_l ? 32 : 16;

            d->vsib = op[1] == 'd' && d->vex_w ? (full / 2 < 16 ? 16 : full / 2) : full;
            put_memory(d, o, d->vex_w ? 8 : 4, true, out);
            d->vsib = 0;
            return;
        case 'G':
            put(o, "%s", gpr(d, modrm_reg(d), bytes));
            return;
        case 'R':
            put(o, "%s", gpr(d, modrm_rm(d), bytes));
            return;
        case 'V':
            put(o, "%s%d", vector_name(bytes), vector_reg(d));
            return;
        case 'U':
            put(o, "%s%d", vector_name(bytes), vector_rm(d));
            return;
        case 'H':
            // Hm is only there between registers.
            put(o, "%s%d", vector_name(!strcmp(size, "m") ? (d->vex_l ? 32 : 16) : bytes), d->vvvv);
            return;
        case 'B':
            put(o, "%s", gpr(d, d->vvvv, bytes));
            return;
        case 'L':
            put(o, "%s%d", vector_name(bytes), (int)(next(d) >> 4) & (d->mode == 64 ? 15 : 7));
            return;
        case 'P':
            put(o, "MM%d", d->modrm >> 3 & 7);
            return;
        case 'N':
            put(o, "MM%d", d->modrm & 7);
            return;
        case 'S':
            // There are six segment registers: 6 and 7 are no instruction.
            if((d->modrm >> 3 & 7) > 5) d->failed = true;

            put(o, "%s", segments[d->modrm >> 3 & 7]);
            return;
        case 'C':
            put(o, "CR%d", modrm_reg(d));
            return;
        case 'D':
            put(o, "DR%d", modrm_reg(d));
            return;
        case 'Z':
            put(o, "%s", gpr(d, (d->code[d->at - 1] & 7) | (d->rex & 1 ? 8 : 0) | (d->b4 ? 16 : 0), bytes));
            return;
        case 'I':
        {
            if(!strcmp(size, "bs"))
            {
                // A byte sign-extended to the operand size, shown signed as DEBUG does.
                int64_t value = sign_extend(next_n(d, 1), 1);

                put(o, "%c", value < 0 ? '-' : '+');
                hex(o, (uint64_t)(value < 0 ? -value : value), 2);
                return;
            }

            if(!strcmp(size, "v"))
            {
                hex(o, next_n(d, d->opsize / 8), d->opsize / 4);
                return;
            }

            int n = !strcmp(size, "z") ? (d->opsize == 16 ? 2 : 4) : bytes;

            hex(o, next_n(d, n), n * 2);
            return;
        }
        case 'J':
        {
            int      n      = !strcmp(size, "b") ? 1 : (d->opsize == 16 ? 2 : 4);
            int64_t  offset = sign_extend(next_n(d, n), n);
            uint64_t target = d->next_ip + (uint64_t)offset;

            if(mode == 16 || d->opsize == 16)
                target &= 0xFFFF;
            else if(mode == 32)
                target &= 0xFFFFFFFF;

            out->has_target = true;
            out->target     = target;
            hex(o, target, mode == 64 ? 16 : mode == 32 ? 8 : 4);
            return;
        }
        case 'O':
        {
            uint64_t offset = next_n(d, d->address_size / 8);

            put(o, "%s", bytes != other_size ? size_name(bytes) : "");

            if(d->segment >= 0) put(o, "%s:", segments[d->segment]);

            put(o, "[");
            hex(o, offset, d->address_size / 4);
            put(o, "]");
            out->memory = (x86_memory){.present      = true,
                                       .size         = (uint8_t)bytes,
                                       .base         = -1,
                                       .index        = -1,
                                       .scale        = 1,
                                       .segment      = (int8_t)d->segment,
                                       .displacement = (int64_t)offset};
            return;
        }
        case 'A':
        {
            uint64_t offset   = next_n(d, d->opsize == 16 ? 2 : 4);
            uint64_t selector = next_n(d, 2);

            hex(o, selector, 4);
            put(o, ":");
            hex(o, offset, d->opsize == 16 ? 4 : 8);
            return;
        }
        default:
            break;
    }

    // Fixed operands.
    if(!strcmp(op, "rAX"))
        put(o, "%s", gpr(d, 0, d->opsize / 8));
    else if(!strcmp(op, "eAX"))
        put(o, "%s", d->opsize == 16 ? "AX" : "EAX");
    else if(!strcmp(op, "STi"))
        put(o, "ST(%d)", d->modrm & 7);
    else
        put(o, "%s", op);
}

// ----- Decoding

static bool has_flag(const entry *e, const char *flag) { return strstr(e->flags, flag) != NULL; }

/** "&n": the form for VEX.W or EVEX.W; outside 64-bit code W cannot make general registers 64-bit (o64). */
static const char *w_form(decoder *d, const char *text)
{
    const char *const *forms = x86_wforms[strtoul(text + 1, NULL, 10)];

    // There W is taken as clear.
    if(d->vex_w && d->mode != 64 && strstr(forms[1], "o64")) d->vex_w = false;

    return forms[d->vex_w];
}

/** The entry of the opcode, after the prefixes; false when there is none. */
static bool look_up(decoder *d, entry *e, bool *fpu)
{
    uint8_t     opcode = next(d);
    const char *text   = x86_one_byte[opcode];
    entry       main_entry;
    bool        derive = false;  ///< A VEX instruction taken from its SSE form.

    *fpu = false;

    // VEX: C4 and C5, which outside 64-bit code are LES and LDS unless a register ModRM follows. AMD's XOP: 8F, which
    // is POP with ModRM.reg 0, followed by a map of 8 or more, which as ModRM has another reg.
    bool vex =
        (opcode == 0xC4 || opcode == 0xC5) && d->at < d->size && (d->mode == 64 || (d->code[d->at] & 0xC0) == 0xC0);
    bool xop = opcode == 0x8F && d->at < d->size && (d->code[d->at] & 31) >= 8;

    // APX's REX2: the one-byte map or the 0F one, without the opcodes that take no REX2 (REX, the escapes, Jcc,
    // the moffs MOVs, LOOP, JCXZ, relative calls and jumps, and MOV to and from CR and DR). JMPABS and PUSHP/POPP are
    // REX2's own.
    if(d->rex2)
    {
        vex = xop = false;

        if(d->rex2_map1)
        {
            if(opcode == 0x38 || opcode == 0x3A || (opcode >= 0x80 && opcode <= 0x8F) ||
               (opcode >= 0x20 && opcode <= 0x23))
                return false;
        }
        else if((opcode & 0xF0) == 0x40 || (opcode & 0xF0) == 0x70 ||
                (opcode >= 0xA0 && opcode <= 0xA3 && opcode != 0xA1) || (opcode >= 0xE0 && opcode <= 0xE3) ||
                opcode == 0xE8 || opcode == 0xE9 || opcode == 0x0F || opcode == 0x62 || opcode == 0xC4 ||
                opcode == 0xC5 || opcode == 0xD5)
            return false;
        else if(opcode == 0xA1)
        {
            if(d->rex & 8) return false;

            text = "JMPABS|Iq";
        }
        else if(opcode >= 0x50 && opcode <= 0x5F && d->rex & 8)
            text = opcode < 0x58 ? "PUSHP|Zq" : "POPP|Zq";
    }

    // REX2's own instructions have their entry already.
    if(d->rex2 && !d->rex2_map1 && text != x86_one_byte[opcode]) {}
    // EVEX: 62, which outside 64-bit code is BOUND unless a register ModRM follows.
    else if(!d->rex2 && opcode == 0x62 && d->at + 3 <= d->size && (d->mode == 64 || (d->code[d->at] & 0xC0) == 0xC0))
    {
        if(d->rex || d->operand_prefix || d->rep || d->repne || d->lock) return false;

        uint8_t p0 = next(d), p1 = next(d), p2 = next(d);
        int     map = p0 & 7;

        // Maps 1 (0F), 2 (0F 38), 3 (0F 3A), 5 and 6 (AVX-512-FP16). P0's bit 3 and P1's bit 2 are APX's B4 and X4
        // (inverted) in 64-bit code, and clear and set outside it.
        if(map == 0 || map == 7 || (map == 4 && d->mode != 64)) return false;
        if(d->mode != 64 && ((p0 & 8) || !(p1 & 4))) return false;

        int w = p1 >> 7, r = !(p0 >> 7), x = !(p0 >> 6 & 1), b = !(p0 >> 5 & 1);

        d->vex      = true;
        d->evex     = true;
        d->vex_map  = map;
        d->vex_w    = w;
        d->vex_pp   = p1 & 3;
        d->vvvv     = (~p1 >> 3 & 15) | (p2 & 8 ? 0 : 16);
        d->evex_z   = p2 >> 7;
        d->ll       = p2 >> 5 & 3;
        d->evex_b   = p2 >> 4 & 1;
        d->aaa      = p2 & 7;
        d->high_reg = !(p0 >> 4 & 1);
        d->high_rm  = x;
        d->p1       = p1;
        d->p2       = p2;
        d->r4       = d->mode == 64 && d->high_reg;
        d->b4       = d->mode == 64 && (p0 & 8);
        d->x4       = d->mode == 64 && !(p1 & 4);

        if(d->mode == 64)
            d->rex = (uint8_t)(0x40 | w << 3 | r << 2 | x << 1 | b);
        else
        {
            // Outside 64-bit code there are eight registers: the extension bits are ignored, as VEX's are.
            d->high_rm   = false;
            d->high_reg  = false;
            d->vvvv_bit3 = d->vvvv & 8;
            d->vvvv &= 7;
        }

        d->operand_prefix = d->vex_pp == 1;
        d->rep            = d->vex_pp == 2;
        d->repne          = d->vex_pp == 3;
        d->opsize         = w && d->mode == 64 ? 64 : 32;
        opcode            = next(d);
        text              = x86_evex[map <= 3 ? map - 1 : map - 2][opcode];

        // APX's map 4: legacy instructions, whose operand size 66 and W choose; P2 is ND, NF and the condition.
        if(map == 4)
        {
            d->apx    = true;
            d->opsize = w ? 64 : d->vex_pp == 1 ? 16 : 32;
            text      = x86_apx[opcode];
        }
    }
    else if(vex || xop)
    {
        if(d->rex || d->operand_prefix || d->rep || d->repne || d->lock) return false;

        uint8_t b1 = next(d), b2 = b1;
        int     w = 0, r = !(b1 >> 7), x = 0, b = 0, map = 1;

        if(opcode != 0xC5)
        {
            x   = !(b1 >> 6 & 1);
            b   = !(b1 >> 5 & 1);
            map = b1 & 31;
            b2  = next(d);
            w   = b2 >> 7;
        }

        if(xop ? map > 10 || (b2 & 3) : map < 1 || map > 3) return false;

        d->vex     = true;
        d->vex_map = map;
        d->vvvv    = (~b2 >> 3) & (d->mode == 64 ? 15 : 7);
        d->vex_l   = b2 >> 2 & 1;
        d->vex_w   = w;
        d->vex_pp  = b2 & 3;

        if(d->mode == 64) d->rex = (uint8_t)(0x40 | w << 3 | r << 2 | x << 1 | b);

        switch(b2 & 3)
        {
            case 1:
                d->operand_prefix = true;
                break;
            case 2:
                d->rep = true;
                break;
            case 3:
                d->repne = true;
                break;
            default:
                break;
        }

        d->opsize = w && d->mode == 64 ? 64 : 32;
        opcode    = next(d);
        text      = xop ? x86_xop[map - 8][opcode] : x86_vex_only[map - 1][opcode];

        if(!text && !xop)
        {
            text   = map == 1 ? x86_two_byte[opcode] : map == 2 ? x86_three_byte_38[opcode] : x86_three_byte_3a[opcode];
            derive = true;
        }
    }
    else if(opcode == 0x0F || (d->rex2 && d->rex2_map1))
    {
        uint8_t second = d->rex2 ? opcode : next(d);  // REX2.M0 stands for the 0F.

        text = x86_two_byte[second];

        if(second == 0x38) text = x86_three_byte_38[next(d)];
        if(second == 0x3A) text = x86_three_byte_3a[next(d)];
    }
    else if(opcode >= 0xD8 && opcode <= 0xDF)
    {
        read_modrm(d);

        int reg = d->modrm >> 3 & 7;

        text = (d->modrm >> 6) == 3 ? x86_fpu_register[opcode - 0xD8][d->modrm - 0xC0]
                                    : x86_fpu_memory[opcode - 0xD8][reg];
        *fpu = true;
    }
    else if(opcode == 0x63 && d->mode == 64)
        text = "MOVSXD|Gv,Ed";
    else if(opcode == 0x90 && (d->rex & 1))
        text = "XCHG|Zv,rAX";
    else if(opcode == 0x90 && d->rep)
    {
        d->rep = false;
        text   = "PAUSE|";
    }

    if(!text || d->failed) return false;

    if(text[0] == '$')
    {
        text = sse_form(d, (unsigned)strtoul(text + 1, NULL, 10));

        if(!text) return false;
    }

    if(text[0] == '&') text = w_form(d, text);

    static char vexed[96];

    if(derive && text[0] != '#')
    {
        if(!x86_vexify(text, vexed, sizeof(vexed))) return false;

        text = vexed;
    }

    if(text[0] == '#')
    {
        split(text, NULL, &main_entry);

        const x86_group *g = &x86_groups[strtoul(text + 1, NULL, 10)];

        read_modrm(d);

        int         reg    = d->modrm >> 3 & 7;
        const char *member = (d->modrm >> 6) == 3 && g->registers[reg] ? g->registers[reg] : g->memory[reg];

        if(!member) return false;

        if(member[0] == '!') member = x86_special[strtoul(member + 1, NULL, 10)][d->modrm & 7];
        if(member && member[0] == '$') member = sse_form(d, (unsigned)strtoul(member + 1, NULL, 10));
        if(member && member[0] == '&') member = w_form(d, member);
        if(!member) return false;

        if(derive)
        {
            if(!x86_vexify(member, vexed, sizeof(vexed))) return false;

            member = vexed;
        }

        split(member, &main_entry, e);

        return true;
    }

    if(text[0] == '%') return false;

    split(text, NULL, e);
    return true;
}

/** EVEX's rounding between registers ({RN-SAE} to {RZ-SAE}, by EVEX.L'L), or {SAE}, as an operand of its own. */
static void put_rounding(const decoder *d, out_text *o, const entry *e)
{
    static const char *const modes[] = {"RN", "RD", "RU", "RZ"};

    if(has_flag(e, "er"))
        put(o, ",{%s-SAE}", modes[d->ll]);
    else
        put(o, ",{SAE}");
}

/** One pass: @p length is the instruction's length once a first pass has found it, else 0. */
static void decode_pass(const uint8_t *code, size_t size, uint64_t address, int mode, size_t length,
                        x86_instruction *out)
{
    decoder  d = {.code = code, .size = size, .mode = mode, .segment = -1, .next_ip = address + length};
    char     text[128];
    out_text o = {text, sizeof(text), 0};

    memset(out, 0, sizeof(*out));

    // Prefixes; in 64-bit code a REX prefix counts only right before the opcode.
    for(;;)
    {
        if(d.at >= size || d.at >= X86_MAX_LENGTH) break;

        uint8_t b = code[d.at];

        if(b == 0x66)
            d.operand_prefix = true;
        else if(b == 0x67)
            d.address_prefix = true;
        else if(b == 0xF0)
            d.lock = true;
        else if(b == 0xF3)
        {
            d.rep   = true;
            d.repne = false;
        }
        else if(b == 0xF2)
        {
            d.repne = true;
            d.rep   = false;
        }
        else if(b == 0x26 || b == 0x2E || b == 0x36 || b == 0x3E)
            d.segment = (b >> 3) & 3;
        else if(b == 0x64 || b == 0x65)
            d.segment = b - 0x60;
        else if(mode == 64 && b == 0xD5 && d.at + 1 < size)
        {
            // APX's REX2: M0 R4 X4 B4 W R3 X3 B3, last before the opcode.
            uint8_t payload = code[d.at + 1];

            d.rex2      = true;
            d.rex2_map1 = payload >> 7;
            d.r4        = payload >> 6 & 1;
            d.x4        = payload >> 5 & 1;
            d.b4        = payload >> 4 & 1;
            d.rex       = (uint8_t)(0x40 | (payload & 15));
            d.at += 2;
            break;
        }
        else if(mode == 64 && b >= 0x40 && b <= 0x4F)
        {
            d.rex = b;
            d.at++;

            // Another prefix after REX cancels it.
            if(d.at < size && (code[d.at] == 0x66 || code[d.at] == 0x67 || code[d.at] == 0xF0 || code[d.at] == 0xF2 ||
                               code[d.at] == 0xF3 || (code[d.at] >= 0x40 && code[d.at] <= 0x4F)))
            {
                d.rex = 0;
                continue;
            }

            break;
        }
        else
            break;

        d.rex = 0;
        d.at++;
    }

    // In 64-bit code only FS and GS overrides mean anything.
    if(mode == 64 && d.segment >= 0 && d.segment < 4) d.segment = -1;

    d.opsize       = mode == 16 ? (d.operand_prefix ? 32 : 16) : (d.operand_prefix ? 16 : 32);
    d.address_size = mode == 64   ? (d.address_prefix ? 32 : 64)
                     : mode == 32 ? (d.address_prefix ? 16 : 32)
                                  : (d.address_prefix ? 32 : 16);

    if(d.rex & 8) d.opsize = 64;

    entry e;
    bool  fpu;
    bool  ok = look_up(&d, &e, &fpu);

    // APX's map 4: the entry's form for ND, NF and the condition; P2's z and L'L are clear, and its low two bits are
    // ignored but for a condition, as LLVM does.
    bool nf_mark = false, dfv = false;

    // APX's EVEX forms of VEX instructions: P2 has NF, like map 4's.
    if(ok && d.evex && has_flag(&e, "apx")) d.apx = true;

    if(ok && d.apx)
    {
        char text[160], form[160];

        snprintf(text, sizeof(text), "%s|%s|%s", e.name, e.operands, e.flags);
        ok = x86_apx_form(text, d.p2 >> 4 & 1, d.p2 >> 2 & 1, d.p2 & 15, form, sizeof(form)) && !(d.p2 & 0xE0);

        if(ok)
        {
            split(form, NULL, &e);

            // Choosing the 66 form took it as a mandatory prefix: in map 4 it is the operand size.
            d.opsize = d.vex_w ? 64 : d.vex_pp == 1 && d.vex_map == 4 ? 16 : 32;

            dfv     = has_flag(&e, "cc");
            nf_mark = (d.p2 & 4) && !dfv && !has_flag(&e, "cf");

            // Outside map 4, P2's low two bits are clear, as LLVM reads them.
            if(d.vex_map != 4 && (d.p2 & 3)) ok = false;

            // CCMPcc and CTESTcc keep their default flags in vvvv.
            if(dfv) d.vvvv = 0;
        }
    }

    // sw: VEX.W swaps the last two operands (FMA4, and XOP's which take a register or memory in either place).
    if(ok && d.vex && d.vex_w && has_flag(&e, "sw"))
    {
        char *last = strrchr(e.operands, ','), *before = last;

        while(before > e.operands && before[-1] != ',') before--;

        char swapped[48];

        snprintf(swapped, sizeof(swapped), "%s,%.*s", last + 1, (int)(last - before), before);
        memcpy(before, swapped, strlen(swapped) + 1);
    }

    if(ok && mode == 64 && has_flag(&e, "i64")) ok = false;
    if(ok && mode != 64 && has_flag(&e, "o64")) ok = false;

    if(ok && mode == 64)
    {
        if(has_flag(&e, "f64") || (has_flag(&e, "d64") && !d.operand_prefix)) d.opsize = 64;
    }

    if(ok && needs_modrm(e.operands)) read_modrm(&d);

    // An operand that must be memory cannot be a register.
    if(ok && d.has_modrm && (d.modrm >> 6) == 3 && memory_only(e.operands)) ok = false;

    // w1 and w0: instructions that VEX.W must be set or clear for.
    if(ok && d.vex && has_flag(&e, "w1") && !d.vex_w) ok = false;
    if(ok && d.vex && has_flag(&e, "w0") && d.vex_w) ok = false;

    // l0: instructions that VEX.L must be clear for; qq operands are 256 bits, which it must be set for.
    if(ok && d.vex && !d.evex && has_flag(&e, "l0") && d.vex_l) ok = false;
    if(ok && d.vex && !d.evex && has_flag(&e, "l1") && !d.vex_l) ok = false;
    if(ok && d.vex && !d.evex && strstr(e.operands, "qq") && !d.vex_l) ok = false;

    // VEX and EVEX operands that ModRM.rm gives only as a register: general (R), vector (U), opmask or tile.
    if(ok && d.vex && (d.modrm >> 6) != 3)
    {
        char copy[48];

        snprintf(copy, sizeof(copy), "%s", e.operands);

        for(char *t = strtok(copy, ","); t && ok; t = strtok(NULL, ","))
            if(t[0] == 'R' || t[0] == 'U' || !strcmp(t, "Xm") || !strcmp(t, "Tm")) ok = false;
    }

    // EVEX: the vector length, or 512 bits with rounding (er) or SAE between registers; ly and lz instructions need
    // 256 or 512 bits, or 512. Masks: nk takes none, km needs one, nz cannot zero, and zeroing needs a mask.
    bool rounding = false;

    if(ok && d.evex && !d.apx)
    {
        if(d.evex_b && (d.modrm >> 6) == 3)
        {
            rounding = true;
            d.vl     = 64;

            if(!has_flag(&e, "er") && !has_flag(&e, "sae")) ok = false;
        }
        else
            d.vl = 16 << d.ll;

        if(d.ll == 3 && !rounding) ok = false;
        if(has_flag(&e, "l0") && d.ll && !rounding) ok = false;
        if(has_flag(&e, "ly") && d.vl < 32) ok = false;
        if(has_flag(&e, "lz") && d.vl < 64) ok = false;
        if(has_flag(&e, "nk") && (d.aaa || d.evex_z)) ok = false;
        if(has_flag(&e, "km") && !d.aaa) ok = false;
        if(has_flag(&e, "nz") && d.evex_z) ok = false;

        // APX's X4 means nothing where no index takes it; with rounding, P1's bit 2
        // clear was AVX10.2's 256-bit rounding, which its final version leaves out.
        if(rounding && d.x4) ok = false;

        // A vector register in ModRM.rm has its fifth bit in EVEX.X: B4 is not for it.
        if(d.b4 && (d.modrm >> 6) == 3 && !strpbrk(e.operands, "ER")) ok = false;

        // Nor to an opmask. EVEX.X means nothing for tiles.
        if(d.evex_z && e.operands[0] == 'X') ok = false;
        if(strstr(e.operands, "Tm") && d.high_rm) ok = false;

        // Zeroing cannot apply to a store to memory.
        if(d.evex_z && (d.modrm >> 6) != 3 && strchr("WMEK", e.operands[0])) ok = false;

        d.element   = has_flag(&e, "e1")   ? 1
                      : has_flag(&e, "e2") ? 2
                      : has_flag(&e, "e4") ? 4
                      : has_flag(&e, "e8") ? 8
                                           : 0;
        d.broadcast = has_flag(&e, "b2")   ? 2
                      : has_flag(&e, "b4") ? 4
                      : has_flag(&e, "b8") ? 8
                      : has_flag(&e, "bw") ? (d.vex_w ? 8 : 4)
                                           : 0;
    }

    // VEX.vvvv must be 1111 (no register) where the instruction has no operand there; EVEX.V' is a VSIB index's.
    if(ok && d.evex && strchr(e.operands, 'K'))
    {
        d.vsib_high = d.vvvv & 16;
        d.vvvv &= 15;
    }
    if(ok && d.vex && (d.vvvv || d.vvvv_bit3) && !strchr(e.operands, 'H') && !strchr(e.operands, 'B') &&
       !strstr(e.operands, "Th") && !strstr(e.operands, "Xh"))
        ok = false;
    if(ok && d.vex && (d.vvvv || d.vvvv_bit3) && strstr(e.operands, "Hm") && (d.modrm >> 6) != 3) ok = false;

    if(!ok || d.failed)
    {
        out->length = 1;
        out->valid  = false;
        snprintf(out->text, sizeof(out->text), "DB      %02X", code[0]);
        return;
    }

    // The name, by operand size, address size, ModRM form or REX.W.
    char *name = e.name;

    if(name[0] == '@')
    {
        memmove(name, name + 1, strlen(name));
        choose(name, d.address_size == 16 ? 0 : d.address_size == 32 ? 1 : 2);
    }
    else
        choose(name, d.opsize == 16 ? 0 : d.opsize == 32 ? 1 : 2);

    char *tilde = strchr(name, '~');

    if(tilde)
    {
        if(d.vex && !d.has_modrm ? d.vex_l : (d.modrm >> 6) == 3)
            memmove(name, tilde + 1, strlen(tilde + 1) + 1);
        else
            *tilde = '\0';
    }

    char *caret = strchr(name, '^');

    if(caret)
    {
        if(d.rex & 8 || d.vex_w)
            memmove(name, caret + 1, strlen(caret + 1) + 1);
        else
            *caret = '\0';
    }

    // Prefixes shown with the instruction.
    bool string =
        !e.operands[0] && (!strncmp(name, "MOVS", 4) || !strncmp(name, "CMPS", 4) || !strncmp(name, "SCAS", 4) ||
                           !strncmp(name, "LODS", 4) || !strncmp(name, "STOS", 4) || !strncmp(name, "INS", 3) ||
                           !strncmp(name, "OUTS", 4));

    if(d.lock) put(&o, "LOCK ");
    if(nf_mark) put(&o, "{NF} ");

    if(string && (d.rep || d.repne))
    {
        bool compares = !strncmp(name, "CMPS", 4) || !strncmp(name, "SCAS", 4);

        put(&o, "%s ", d.repne ? "REPNZ" : compares ? "REPZ" : "REP");
        out->flow = X86_FLOW_REPEAT;
    }

    // MS-DOS DEBUG writes the mnemonic in a column of eight.
    size_t start = o.length;

    put(&o, "%s", name);

    // The operands, in a second pass once all bytes are known, as relative targets are counted from the end.
    char     operands[4][16];
    unsigned count = 0;

    if(e.operands[0])
    {
        for(char *p = e.operands; p && count < 4;)
        {
            char  *comma = strchr(p, ',');
            size_t n     = comma ? (size_t)(comma - p) : strlen(p);

            snprintf(operands[count++], sizeof(operands[0]), "%.*s", (int)n, p);
            p = comma ? comma + 1 : NULL;
        }
    }

    // Each operand's size is shown only where no register operand gives it.
    int register_bytes = 0;

    for(unsigned i = 0; i < count && !register_bytes; i++) register_bytes = register_size(&d, operands[i]);

    // MOVZX and MOVSX widen: their memory operand's size is always shown.
    if(!strncmp(name, "MOVZX", 5) || !strncmp(name, "MOVSX", 5)) register_bytes = -1;

    if(count)
    {
        size_t name_length = o.length - start;

        for(size_t n = name_length; n < 8; n++) put(&o, " ");

        if(name_length >= 8) put(&o, " ");

        // CCMPcc's and CTESTcc's default flags: vvvv's bits, as they are, OF SF ZF CF.
        if(dfv)
        {
            static const char *const names[] = {"CF", "ZF", "SF", "OF"};
            unsigned                 bits    = d.p1 >> 3 & 15;
            bool                     any     = false;

            put(&o, "{DFV=");

            for(int bit = 3; bit >= 0; bit--)
                if(bits >> bit & 1)
                {
                    put(&o, "%s%s", any ? "," : "", names[bit]);
                    any = true;
                }

            put(&o, "} ");
        }

        // Immediates come after the ModRM bytes, in operand order: decode them all now.
        bool first = true;

        for(unsigned i = 0; i < count; i++)
        {
            // Hm is VEX.vvvv's register only between registers (VMOVSS, VMOVSD).
            if(!strcmp(operands[i], "Hm") && (d.modrm >> 6) != 3) continue;

            // EVEX's rounding or SAE comes after the vector registers, before an immediate or a general register.
            if(rounding && i && (operands[i][0] == 'I' || operands[i][0] == 'E'))
            {
                put_rounding(&d, &o, &e);
                rounding = false;
            }

            if(!first) put(&o, ",");

            put_operand(&d, &o, operands[i], register_bytes, out);

            // The opmask, and zeroing, follow the destination.
            if(first && d.evex && !d.apx && (d.aaa || d.evex_z)) put(&o, "{K%d}%s", d.aaa, d.evex_z ? "{Z}" : "");

            first = false;
        }

        if(rounding) put_rounding(&d, &o, &e);
    }

    if(d.failed)
    {
        out->length = 1;
        out->valid  = false;
        snprintf(out->text, sizeof(out->text), "DB      %02X", code[0]);
        return;
    }

    // Relative operands and RIP-relative memory were computed before the immediates that follow them were read: fix
    // them up with the final length.
    out->length = (uint8_t)d.at;
    out->valid  = true;
    snprintf(out->text, sizeof(out->text), "%s", text);

    // The flow of the program.
    if(!strcmp(name, "JMP") || !strcmp(name, "LJMP") || !strcmp(name, "JMPABS"))
        out->flow = X86_FLOW_JUMP;
    else if(name[0] == 'J' || !strncmp(name, "LOOP", 4))
        out->flow = X86_FLOW_BRANCH;
    else if(!strcmp(name, "CALL"))
        out->flow = X86_FLOW_CALL;
    else if(!strncmp(name, "RET", 3) || !strncmp(name, "IRET", 4) || !strcmp(name, "SYSRET"))
        out->flow = X86_FLOW_RETURN;
    else if(!strcmp(name, "INT") || !strcmp(name, "INTO") || !strcmp(name, "INT1") || !strcmp(name, "SYSCALL"))
        out->flow = X86_FLOW_INTERRUPT;
}

void x86_decode(const uint8_t *code, size_t size, uint64_t address, int mode, x86_instruction *out)
{
    // The first pass finds the length, which relative operands need; the second writes them.
    decode_pass(code, size, address, mode, 0, out);

    if(out->valid) decode_pass(code, size, address, mode, out->length, out);
}