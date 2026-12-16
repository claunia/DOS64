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
 * @file assemble.c
 * @brief Assembling DEBUG's text to x86 instructions, from the decoder's tables.
 *
 * Every entry of the tables whose mnemonic matches is tried, at each operand size it allows, and the shortest encoding
 * that fits the operands is kept: a short jump before a near one, a sign-extended byte before a full immediate. Numbers
 * are hexadecimal, as everywhere in DEBUG; jump and call targets are addresses.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <x86/x86.h>

#include "tables.h"

// ----- Operands

/** The base of a RIP-relative address, past the 32 general registers. */
#define RIP_BASE 32

typedef enum
{
    OPERAND_NONE,
    OPERAND_REGISTER,
    OPERAND_MEMORY,
    OPERAND_IMMEDIATE,
    OPERAND_FAR,       ///< selector:offset
    OPERAND_ROUNDING,  ///< EVEX's {RN-SAE} to {RZ-SAE} (value 0 to 3), or {SAE} (4).
} operand_kind;

typedef enum
{
    CLASS_GPR,
    CLASS_SEGMENT,
    CLASS_CONTROL,
    CLASS_DEBUG,
    CLASS_XMM,
    CLASS_MMX,
    CLASS_ST,
    CLASS_TMM,
    CLASS_MASK,
} register_class;

typedef struct
{
    operand_kind kind;

    // Registers.
    register_class cls;
    int            number;
    int            size;  ///< Bytes, for general-purpose registers.
    bool           high;  ///< AH, CH, DH, BH: no REX allowed.
    bool           rex;   ///< SPL, BPL, SIL, DIL and R8B up: REX needed.

    // Memory.
    int     mem_size;            ///< From BYTE PTR and the like, 0 when not given.
    int     segment;             ///< -1 for none.
    int     base, index, scale;  ///< -1 for none; RIP_BASE for RIP.
    int     index_size;          ///< 16 or 32 when the index is a vector register (VSIB), 0 otherwise.
    int     address_size;        ///< 0 when only a displacement.
    bool    has_displacement;
    int64_t displacement;
    bool    far;  ///< FAR.

    // EVEX: {Kn} and {Z} after an operand, {1TOn} after memory.
    int  mask;
    bool zero;
    int  broadcast;

    // Immediates.
    int64_t  value;
    bool     sign;  ///< Written with + or -, as DEBUG writes sign-extended bytes.
    uint64_t selector;
} operand;

// clang-format off
// R16 to R31 are APX's.
static const char *const gpr_names[4][32] = {
    {"AL", "CL", "DL", "BL", "AH", "CH", "DH", "BH",
     "R8B", "R9B", "R10B", "R11B", "R12B", "R13B", "R14B", "R15B",
     "R16B", "R17B", "R18B", "R19B", "R20B", "R21B", "R22B", "R23B",
     "R24B", "R25B", "R26B", "R27B", "R28B", "R29B", "R30B", "R31B"},
    {"AX", "CX", "DX", "BX", "SP", "BP", "SI", "DI",
     "R8W", "R9W", "R10W", "R11W", "R12W", "R13W", "R14W", "R15W",
     "R16W", "R17W", "R18W", "R19W", "R20W", "R21W", "R22W", "R23W",
     "R24W", "R25W", "R26W", "R27W", "R28W", "R29W", "R30W", "R31W"},
    {"EAX", "ECX", "EDX", "EBX", "ESP", "EBP", "ESI", "EDI",
     "R8D", "R9D", "R10D", "R11D", "R12D", "R13D", "R14D", "R15D",
     "R16D", "R17D", "R18D", "R19D", "R20D", "R21D", "R22D", "R23D",
     "R24D", "R25D", "R26D", "R27D", "R28D", "R29D", "R30D", "R31D"},
    {"RAX", "RCX", "RDX", "RBX", "RSP", "RBP", "RSI", "RDI",
     "R8", "R9", "R10", "R11", "R12", "R13", "R14", "R15",
     "R16", "R17", "R18", "R19", "R20", "R21", "R22", "R23",
     "R24", "R25", "R26", "R27", "R28", "R29", "R30", "R31"},
};
// clang-format on
static const char *const segment_names[] = {"ES", "CS", "SS", "DS", "FS", "GS"};

/** A register's name: false when @p name is none. */
static bool parse_register(const char *name, operand *o)
{
    static const int sizes[] = {1, 2, 4, 8};

    for(int s = 0; s < 4; s++)
        for(int n = 0; n < 32; n++)
            if(!strcmp(name, gpr_names[s][n]))
            {
                *o      = (operand){.kind = OPERAND_REGISTER, .cls = CLASS_GPR, .number = n, .size = sizes[s]};
                o->high = s == 0 && n >= 4 && n < 8;
                o->rex  = s == 0 && n >= 8;
                return true;
            }

    // The REX-only byte registers.
    static const char *const low[] = {"SPL", "BPL", "SIL", "DIL"};

    for(int n = 0; n < 4; n++)
        if(!strcmp(name, low[n]))
        {
            *o = (operand){.kind = OPERAND_REGISTER, .cls = CLASS_GPR, .number = 4 + n, .size = 1, .rex = true};
            return true;
        }

    for(int n = 0; n < 6; n++)
        if(!strcmp(name, segment_names[n]))
        {
            *o = (operand){.kind = OPERAND_REGISTER, .cls = CLASS_SEGMENT, .number = n, .size = 2};
            return true;
        }

    int  number;
    char extra;

    if(sscanf(name, "CR%d%c", &number, &extra) == 1 && number >= 0 && number < 16)
        *o = (operand){.kind = OPERAND_REGISTER, .cls = CLASS_CONTROL, .number = number};
    else if(sscanf(name, "DR%d%c", &number, &extra) == 1 && number >= 0 && number < 16)
        *o = (operand){.kind = OPERAND_REGISTER, .cls = CLASS_DEBUG, .number = number};
    else if(sscanf(name, "XMM%d%c", &number, &extra) == 1 && number >= 0 && number < 32)
        *o = (operand){.kind = OPERAND_REGISTER, .cls = CLASS_XMM, .number = number, .size = 16};
    else if(sscanf(name, "YMM%d%c", &number, &extra) == 1 && number >= 0 && number < 32)
        *o = (operand){.kind = OPERAND_REGISTER, .cls = CLASS_XMM, .number = number, .size = 32};
    else if(sscanf(name, "ZMM%d%c", &number, &extra) == 1 && number >= 0 && number < 32)
        *o = (operand){.kind = OPERAND_REGISTER, .cls = CLASS_XMM, .number = number, .size = 64};
    else if(sscanf(name, "K%d%c", &number, &extra) == 1 && number >= 0 && number < 8)
        *o = (operand){.kind = OPERAND_REGISTER, .cls = CLASS_MASK, .number = number};
    else if(sscanf(name, "TMM%d%c", &number, &extra) == 1 && number >= 0 && number < 8)
        *o = (operand){.kind = OPERAND_REGISTER, .cls = CLASS_TMM, .number = number};
    else if(sscanf(name, "MM%d%c", &number, &extra) == 1 && number >= 0 && number < 8)
        *o = (operand){.kind = OPERAND_REGISTER, .cls = CLASS_MMX, .number = number, .size = 8};
    else if(!strcmp(name, "ST"))
        *o = (operand){.kind = OPERAND_REGISTER, .cls = CLASS_ST, .number = 0};
    else if(sscanf(name, "ST(%d)%c", &number, &extra) == 1 && number >= 0 && number < 8)
        *o = (operand){.kind = OPERAND_REGISTER, .cls = CLASS_ST, .number = number, .size = 1};
    else
        return false;

    return true;
}

/** A hexadecimal number, with an optional sign. */
static bool parse_number(const char *text, int64_t *value, bool *sign)
{
    bool negative = false;

    *sign = false;

    if(*text == '+' || *text == '-')
    {
        negative = *text == '-';
        *sign    = true;
        text++;
    }

    if(!isxdigit((unsigned char)*text)) return false;

    char              *end;
    unsigned long long v = strtoull(text, &end, 16);

    if(*end == 'H') end++;
    if(*end) return false;

    *value = negative ? -(int64_t)v : (int64_t)v;
    return true;
}

/** The inside of [ ]: registers, a scale, a displacement. */
static bool parse_address(char *text, operand *o)
{
    o->base = o->index = -1;
    o->scale           = 1;

    // Terms separated by + and -, each a register, a register*scale or a number.
    char *p = text;

    while(*p)
    {
        int sign = 1;

        if(*p == '+' || *p == '-')
        {
            sign = *p == '-' ? -1 : 1;
            p++;
        }

        char *end = p;

        while(*end && *end != '+' && *end != '-') end++;

        char saved = *end;

        *end = '\0';

        char *star  = strchr(p, '*');
        int   scale = 1;

        if(star)
        {
            *star = '\0';
            scale = atoi(star + 1);

            if(scale != 1 && scale != 2 && scale != 4 && scale != 8) return false;
        }

        operand r;

        if(!strcmp(p, "RIP") && sign > 0)
            o->base = RIP_BASE;
        else if(parse_register(p, &r) && r.cls == CLASS_XMM && sign > 0)
        {
            // A vector of indices (VSIB), whether or not a base came first.
            if(o->index >= 0) return false;

            o->index      = r.number;
            o->index_size = r.size;
            o->scale      = scale;
        }
        else if(parse_register(p, &r) && r.cls == CLASS_GPR && r.size >= 2 && sign > 0)
        {
            int size = r.size == 2 ? 16 : r.size == 4 ? 32 : 64;

            if(o->address_size && o->address_size != size) return false;

            o->address_size = size;

            if(star || o->base >= 0)
            {
                if(o->index >= 0) return false;

                o->index = r.number;
                o->scale = scale;
            }
            else
                o->base = r.number;
        }
        else
        {
            int64_t value;
            bool    signed_number;

            if(star || !parse_number(p, &value, &signed_number)) return false;

            o->displacement += sign * value;
            o->has_displacement = true;
        }

        *end = saved;
        p    = end;
    }

    return true;
}

static void upper(char *text)
{
    for(; *text; text++) *text = (char)toupper((unsigned char)*text);
}

static char *trim(char *text)
{
    while(*text == ' ' || *text == '\t') text++;

    size_t n = strlen(text);

    while(n && (text[n - 1] == ' ' || text[n - 1] == '\t')) text[--n] = '\0';

    return text;
}

static bool parse_plain(char *text, operand *o);

static bool parse_operand(char *text, operand *o)
{
    *o   = (operand){.kind = OPERAND_NONE, .segment = -1, .base = -1, .index = -1, .scale = 1};
    text = trim(text);

    // EVEX's rounding as an operand of its own.
    static const char *const roundings[] = {"{RN-SAE}", "{RD-SAE}", "{RU-SAE}", "{RZ-SAE}", "{SAE}"};

    for(int i = 0; i < 5; i++)
        if(!strcmp(text, roundings[i]))
        {
            o->kind  = OPERAND_ROUNDING;
            o->value = i;
            return true;
        }

    // EVEX's opmask, zeroing and broadcast after an operand.
    int  mask = 0, broadcast = 0;
    bool zero = false;

    for(size_t n = strlen(text); n && text[n - 1] == '}'; n = strlen(text))
    {
        char *open = strrchr(text, '{');
        int   value;
        char  extra;

        if(!open) return false;

        if(sscanf(open, "{K%d}%c", &value, &extra) == 1 && value >= 0 && value < 8)
            mask = value;  // K0 is no opmask, written only with {Z}.
        else if(!strcmp(open, "{Z}"))
            zero = true;
        else if(sscanf(open, "{1TO%d}%c", &value, &extra) == 1 && value > 1 && value <= 32)
            broadcast = value;
        else
            return false;

        *open = '\0';
        text  = trim(text);
    }

    if(!parse_plain(text, o)) return false;

    o->mask      = mask;
    o->zero      = zero;
    o->broadcast = broadcast;
    return broadcast == 0 || o->kind == OPERAND_MEMORY;
}

/** An operand without EVEX's marks. */
static bool parse_plain(char *text, operand *o)
{
    int   size = 0;
    bool  far  = false;
    char *p    = text;

    // Size and FAR.
    static const struct
    {
        const char *word;
        int         size;
    } sizes[] = {
        {   "BYTE",  1},
        {   "WORD",  2},
        {  "DWORD",  4},
        {  "FWORD",  6},
        {  "QWORD",  8},
        {  "TBYTE", 10},
        {"XMMWORD", 16},
        {"YMMWORD", 32},
    };

    for(unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++)
    {
        size_t n = strlen(sizes[i].word);

        if(!strncmp(p, sizes[i].word, n) && (p[n] == ' ' || p[n] == '['))
        {
            size = sizes[i].size;
            p    = trim(p + n);

            if(!strncmp(p, "PTR", 3)) p = trim(p + 3);

            break;
        }
    }

    if(!strncmp(p, "FAR ", 4) || !strncmp(p, "FAR[", 4))
    {
        far = true;
        p   = trim(p + 3);
    }

    // A segment override before the brackets.
    int segment = -1;

    for(int n = 0; n < 6; n++)
        if(!strncmp(p, segment_names[n], 2) && p[2] == ':' && p[3] == '[')
        {
            segment = n;
            p += 3;
        }

    if(*p == '[')
    {
        char *close = strchr(p, ']');

        if(!close || trim(close + 1)[0]) return false;

        *close      = '\0';
        o->kind     = OPERAND_MEMORY;
        o->mem_size = size;
        o->segment  = segment;
        o->far      = far;

        char inside[64];

        snprintf(inside, sizeof(inside), "%s", p + 1);

        // Blanks inside the brackets mean nothing.
        char *w = inside;

        for(char *r = inside; *r; r++)
            if(*r != ' ') *w++ = *r;

        *w = '\0';
        return parse_address(inside, o);
    }

    if(size || far || segment >= 0) return false;

    if(parse_register(p, o)) return true;

    // selector:offset, for far jumps and calls.
    char *colon = strchr(p, ':');

    if(colon)
    {
        int64_t selector, offset;
        bool    sign;

        *colon = '\0';

        if(!parse_number(p, &selector, &sign) || !parse_number(colon + 1, &offset, &sign)) return false;

        o->kind     = OPERAND_FAR;
        o->selector = (uint64_t)selector;
        o->value    = offset;
        return true;
    }

    o->kind = OPERAND_IMMEDIATE;
    return parse_number(p, &o->value, &o->sign);
}

// ----- Encoding

typedef struct
{
    int mode;
    int opsize;        ///< 16, 32 or 64: the size the candidate is tried at.
    int address_size;  ///< Of the memory operand.

    uint8_t prefixes[4];
    int     prefix_count;
    uint8_t rex;
    bool    rex_needed, rex_forbidden;
    uint8_t opcode[3];
    int     opcode_length;

    bool     has_modrm;
    int      mod, reg, rm;
    bool     has_sib;
    uint8_t  sib;
    int      displacement_size;
    int64_t  displacement;
    bool     rip_relative;
    uint64_t rip_target;

    int segment;  ///< Override of the memory operand, -1 for none.

    bool vex;        ///< A VEX instruction: these replace REX and the 66, F3 and F2 prefixes.
    int  vex_map;    ///< 1: 0F, 2: 0F 38, 3: 0F 3A; 8 to 10 AMD's XOP maps.
    int  vex_pp;     ///< 0 none, 1 66, 2 F3, 3 F2.
    int  vex_l;      ///< -1 until an operand says, 0 for 128 bits, 1 for 256.
    int  vvvv;       ///< VEX.vvvv's register, 0 for none.
    bool w;          ///< VEX.W, known from the name or the table before the operands are matched.
    bool vsib;       ///< The memory operand takes a vector of indices.
    bool force_sib;  ///< The memory operand needs a SIB byte (AMX's tile loads and stores).

    // APX's fifth bits of the index and of ModRM.rm or the base; high_reg below is ModRM.reg's. Map 4's P2: ND in b,
    // NF in aaa, or the condition of CCMPcc and CTESTcc.
    bool x4, b4;
    bool apx;
    int  condition;  ///< -1 when P2 has no condition.

    // EVEX, with the VEX fields above.
    bool     evex;
    int      vl;         ///< Vector length in bytes.
    bool     high_reg;   ///< EVEX.R' or REX2.R4: ModRM.reg's register is 16 higher.
    int      aaa;        ///< The opmask.
    bool     zero;       ///< Zeroing.
    bool     b;          ///< EVEX.b: broadcast, rounding or SAE.
    int      broadcast;  ///< The element size the instruction broadcasts, 0 when it cannot.
    int      element;    ///< disp8*N's N when it is the element's size (flags e1 to e8).
    int      disp8_n;    ///< disp8*N's N for the memory operand.
    uint8_t  immediate[16];
    int      immediate_length;
    bool     relative;  ///< The immediate is a jump: computed from the target once the length is known.
    int      relative_size;
    uint64_t relative_target;
} encoding;

static int size_letters(const encoding *e, const char *letters)
{
    if(!strcmp(letters, "b")) return 1;
    if(!strcmp(letters, "w")) return 2;
    if(!strcmp(letters, "d") || !strcmp(letters, "ss")) return 4;
    if(!strcmp(letters, "q") || !strcmp(letters, "sd")) return 8;
    int vl = e->evex ? e->vl : e->vex_l == 1 ? 32 : 16;

    if(!strcmp(letters, "x")) return vl;
    if(!strcmp(letters, "xq")) return e->w ? vl : vl / 2 < 16 ? 16 : vl / 2;
    if(!strcmp(letters, "x2")) return vl / 2;
    if(!strcmp(letters, "x4")) return vl / 4;
    if(!strcmp(letters, "x8")) return vl / 8;
    if(!strcmp(letters, "xd")) return vl == 16 ? 8 : vl;
    if(!strcmp(letters, "k")) return e->vex_pp == 1 ? (e->w ? 4 : 1) : (e->w ? 8 : 2);
    if(!strcmp(letters, "dq")) return 16;
    if(!strcmp(letters, "qq")) return 32;
    if(!strcmp(letters, "db")) return 1;
    if(!strcmp(letters, "dw")) return 2;
    if(!strcmp(letters, "t")) return 10;
    if(!strcmp(letters, "v")) return e->opsize / 8;
    if(!strcmp(letters, "z")) return e->opsize == 16 ? 2 : 4;
    if(!strcmp(letters, "y")) return e->opsize == 64 ? 8 : 4;
    if(!strcmp(letters, "p")) return e->opsize == 16 ? 4 : e->opsize == 32 ? 6 : 10;

    return 0;
}

static void put_immediate(encoding *e, uint64_t value, int bytes)
{
    for(int i = 0; i < bytes && e->immediate_length < (int)sizeof(e->immediate); i++)
        e->immediate[e->immediate_length++] = (uint8_t)(value >> (8 * i));
}

static bool fits_signed(int64_t value, int bytes)
{
    if(bytes >= 8) return true;

    int64_t limit = (int64_t)1 << (bytes * 8 - 1);

    return value >= -limit && value < limit;
}

static bool fits_unsigned_or_signed(int64_t value, int bytes)
{
    if(bytes >= 8) return true;

    return fits_signed(value, bytes) || (value >= 0 && (uint64_t)value < (1ULL << (bytes * 8)));
}

/** Puts a register in ModRM.reg (or the opcode for Z), with its REX bit. */
static bool use_register(encoding *e, const operand *o, int where)
{
    if(o->high) e->rex_forbidden = true;
    if(o->rex) e->rex_needed = true;

    if(o->number >= 8)
    {
        if(e->mode != 64) return false;

        if(o->number & 8) e->rex |= where == 0 ? 4 : 1;

        e->rex_needed = true;
    }

    // APX's R16 to R31: REX2.R4 or B4, EVEX.R' or B4.
    if(o->number & 16)
    {
        if(where == 0)
            e->high_reg = true;
        else
            e->b4 = true;
    }

    if(where == 0)
        e->reg = o->number & 7;
    else if(where == 1)
    {
        e->has_modrm = true;
        e->mod       = 3;
        e->rm        = o->number & 7;
    }

    return true;
}

/** The ModRM, SIB and displacement of a memory operand. */
static bool use_memory(encoding *e, const operand *o)
{
    int address_size = o->address_size;

    // Vector indices go only with VSIB, which takes them only, with 32- or 64-bit addressing.
    if((o->index_size != 0) != e->vsib) return false;
    if(e->vsib && !address_size) address_size = e->mode == 64 ? 64 : 32;
    if(e->vsib && address_size == 16) return false;

    e->has_modrm = true;
    e->segment   = o->segment;

    if(!address_size)
    {
        // Only a displacement: RIP-relative in 64-bit code, absolute otherwise; above 2 GiB in 64-bit code and above
        // 64 KiB in 16-bit code it takes 32-bit addressing.
        if(e->mode == 64 && o->displacement > 0x7FFFFFFF && o->displacement <= 0xFFFFFFFF)
        {
            e->mod               = 0;
            e->rm                = 4;
            e->has_sib           = true;
            e->sib               = 0x25;
            e->displacement_size = 4;
            e->displacement      = o->displacement;
            e->address_size      = 32;
            return true;
        }

        if(e->mode == 16 && !fits_unsigned_or_signed(o->displacement, 2))
        {
            e->mod               = 0;
            e->rm                = 5;
            e->displacement_size = 4;
            e->displacement      = o->displacement;
            e->address_size      = 32;
            return fits_unsigned_or_signed(o->displacement, 4);
        }

        if(e->mode == 64)
        {
            e->mod               = 0;
            e->rm                = 5;
            e->displacement_size = 4;
            e->rip_relative      = true;
            e->rip_target        = (uint64_t)o->displacement;
            e->address_size      = 64;
            return true;
        }

        address_size = e->mode;
    }

    if(o->base == RIP_BASE)
    {
        if(e->mode != 64 || o->index >= 0) return false;

        e->mod               = 0;
        e->rm                = 5;
        e->displacement_size = 4;
        e->displacement      = o->displacement;
        e->address_size      = 64;
        return true;
    }

    e->address_size = address_size;

    if(address_size == 16)
    {
        if(e->mode == 64) return false;

        // The 8086's combinations: BX or BP, then SI or DI.
        static const int bases[8][2] = {
            {3,  6},
            {3,  7},
            {5,  6},
            {5,  7},
            {6, -1},
            {7, -1},
            {5, -1},
            {3, -1}
        };
        int b = o->base, i = o->index;

        if(o->scale != 1) return false;

        // SI or DI alone may be written as the base.
        if(i < 0 && (b == 6 || b == 7))
        {
            i = b;
            b = -1;
        }

        if((b == 6 || b == 7) && (i == 3 || i == 5))
        {
            int t = b;

            b = i;
            i = t;
        }

        if(b < 0 && i < 0)
        {
            e->mod               = 0;
            e->rm                = 6;
            e->displacement_size = 2;
            e->displacement      = o->displacement;
            return fits_unsigned_or_signed(o->displacement, 2);
        }

        int rm = -1;

        for(int n = 0; n < 8; n++)
            if((b < 0 ? (bases[n][0] == i && bases[n][1] == -1 && (i == 6 || i == 7))
                      : (bases[n][0] == b && bases[n][1] == i)))
                rm = n;

        if(b < 0 && i >= 0) rm = i == 6 ? 4 : 5;

        if(rm < 0) return false;

        e->rm           = rm;
        e->displacement = o->displacement;

        if(!o->has_displacement && rm != 6)
            e->mod = 0;
        else if(fits_signed(o->displacement, 1))
        {
            e->mod               = 1;
            e->displacement_size = 1;
        }
        else
        {
            e->mod               = 2;
            e->displacement_size = 2;
        }

        return true;
    }

    if(address_size == 64 && e->mode != 64) return false;

    int base = o->base, index = o->index;

    if(index == 4 && !e->vsib) return false;  // RSP cannot be an index.

    if(base >= 0 && base & 8) e->rex |= 1;
    if(base >= 0 && base & 16) e->b4 = true;
    if(index >= 0 && index & 8) e->rex |= 2;

    // A fifth index bit: EVEX.V' for a VSIB index, APX's X4 for a general register.
    if(index >= 0 && index & 16)
    {
        if(e->vsib)
            e->vvvv |= 16;
        else
            e->x4 = true;
    }

    e->displacement = o->displacement;

    bool need_sib = index >= 0 || base < 0 || (base & 7) == 4 || e->force_sib;

    if(base < 0)
    {
        // No base: SIB with base 5 and mod 0, a 32-bit displacement.
        e->mod               = 0;
        e->rm                = 4;
        e->has_sib           = true;
        e->sib               = (uint8_t)((o->scale == 8   ? 3
                                          : o->scale == 4 ? 2
                                          : o->scale == 2 ? 1
                                                          : 0)
                                             << 6 |
                                         (index < 0 ? 4 : index & 7) << 3 | 5);
        e->displacement_size = 4;
        return true;
    }

    e->rm = need_sib ? 4 : base & 7;

    if(need_sib)
    {
        e->has_sib = true;
        e->sib     = (uint8_t)((o->scale == 8   ? 3
                                : o->scale == 4 ? 2
                                : o->scale == 2 ? 1
                                                : 0)
                                   << 6 |
                               (index < 0 ? 4 : index & 7) << 3 | (base & 7));
    }

    // RBP and R13 need a displacement. EVEX's disp8 counts in units of N.
    int n = e->evex && !e->apx && e->disp8_n > 1 ? e->disp8_n : 1;

    if(!o->displacement && (base & 7) != 5)
        e->mod = 0;
    else if(o->displacement % n == 0 && fits_signed(o->displacement / n, 1))
    {
        e->mod               = 1;
        e->displacement_size = 1;
        e->displacement      = o->displacement / n;
    }
    else
    {
        e->mod               = 2;
        e->displacement_size = 4;
    }

    return fits_signed(o->displacement, 4);
}

// ----- Matching

/**
 * Whether a vector register fits the size letters: x is XMM, or YMM with VEX (which sets VEX.L), qq YMM, dq and the
 * scalar sizes XMM.
 */
static bool vector_size(encoding *e, const operand *o, const char *letters)
{
    if(o->kind != OPERAND_REGISTER || o->cls != CLASS_XMM) return false;

    // EVEX: the vector length is chosen beforehand, and sizes below a vector's are an XMM register.
    if(e->evex)
    {
        int bytes = size_letters(e, letters);

        return o->size == (bytes < 16 ? 16 : bytes) && (e->mode == 64 || o->number < 8);
    }

    // ZMM and registers above 15 are EVEX's.
    if(o->size == 64 || o->number >= 16) return false;

    // xq: by VEX.L with VEX.W, an XMM register without it.
    if(!strcmp(letters, "x") || (!strcmp(letters, "xq") && e->w))
    {
        int l = o->size == 32;

        if(l && !e->vex) return false;
        if(e->vex_l >= 0 && e->vex_l != l) return false;

        e->vex_l = l;
        return true;
    }

    if(!strcmp(letters, "qq"))
    {
        if(o->size != 32 || e->vex_l == 0) return false;

        e->vex_l = 1;
        return true;
    }

    return o->size == 16;
}

/** A memory operand of @p bytes, which with EVEX is its disp8*N's N unless the instruction counts elements. */
static bool use_memory_n(encoding *e, const operand *o, int bytes)
{
    if(o->broadcast) return false;

    e->disp8_n = e->element ? e->element : bytes ? bytes : 1;
    return use_memory(e, o);
}

/** Whether an operand fits a table operand, filling in the encoding. */
static bool match(encoding *e, const char *spec, const operand *o, const operand *all, int count, uint64_t address)
{
    if(!strncmp(spec, "FAR ", 4))
    {
        if(o->kind != OPERAND_MEMORY || !o->far) return false;

        return use_memory(e, o);
    }

    char        kind    = spec[0];
    const char *letters = spec + 1;
    int         bytes   = size_letters(e, letters);

    // Named operands.
    static const struct
    {
        const char *name;
        int         cls, number, size;
    } named[] = {
        {"AL",     CLASS_GPR, 0, 1},
        {"CL",     CLASS_GPR, 1, 1},
        {"AX",     CLASS_GPR, 0, 2},
        {"DX",     CLASS_GPR, 2, 2},
        {"ES", CLASS_SEGMENT, 0, 2},
        {"CS", CLASS_SEGMENT, 1, 2},
        {"SS", CLASS_SEGMENT, 2, 2},
        {"DS", CLASS_SEGMENT, 3, 2},
        {"FS", CLASS_SEGMENT, 4, 2},
        {"GS", CLASS_SEGMENT, 5, 2},
    };

    for(unsigned i = 0; i < sizeof(named) / sizeof(named[0]); i++)
        if(!strcmp(spec, named[i].name))
            return o->kind == OPERAND_REGISTER && (int)o->cls == named[i].cls && o->number == named[i].number &&
                   (named[i].cls != CLASS_GPR || o->size == named[i].size);

    if(!strcmp(spec, "rAX"))
        return o->kind == OPERAND_REGISTER && o->cls == CLASS_GPR && o->number == 0 && o->size == e->opsize / 8;
    if(!strcmp(spec, "eAX"))
        return o->kind == OPERAND_REGISTER && o->cls == CLASS_GPR && o->number == 0 &&
               o->size == (e->opsize == 16 ? 2 : 4);
    if(!strcmp(spec, "1") || !strcmp(spec, "3")) return o->kind == OPERAND_IMMEDIATE && o->value == spec[0] - '0';
    if(!strcmp(spec, "ST")) return o->kind == OPERAND_REGISTER && o->cls == CLASS_ST && o->number == 0;
    if(!strcmp(spec, "XMM0"))
        return o->kind == OPERAND_REGISTER && o->cls == CLASS_XMM && o->number == 0 && o->size == 16;
    if(!strcmp(spec, "STi"))
    {
        if(o->kind != OPERAND_REGISTER || o->cls != CLASS_ST) return false;

        e->rm = o->number;
        return true;
    }

    // A memory operand's size, when written, must be the table's; when not, another operand or the table gives it.
    bool memory_ok = o->kind == OPERAND_MEMORY && !o->far && (!o->mem_size || !bytes || o->mem_size == bytes);

    switch(kind)
    {
        case 'E':
            // Edb and Edw: a 32-bit register, or a byte or a word of memory (PEXTRB, PINSRB, PEXTRW).
            if(o->kind == OPERAND_REGISTER)
                return o->cls == CLASS_GPR &&
                       o->size == (!strcmp(letters, "db") || !strcmp(letters, "dw") ? 4 : bytes) &&
                       use_register(e, o, 1);

            return memory_ok && use_memory_n(e, o, bytes);
        case 'M':
            return memory_ok && use_memory_n(e, o, bytes);
        case 'T':
            // AMX tiles: in ModRM.reg (Tr), ModRM.rm between registers (Tm) or VEX.vvvv (Th).
            if(o->kind != OPERAND_REGISTER || o->cls != CLASS_TMM || !e->vex) return false;

            if(letters[0] == 'r')
                e->reg = o->number;
            else if(letters[0] == 'h')
                e->vvvv = o->number;
            else
            {
                e->has_modrm = true;
                e->mod       = 3;
                e->rm        = o->number;
            }

            return true;
        case 'X':
            // Opmask registers: in ModRM.reg (Xr), VEX.vvvv (Xh) or ModRM.rm (Xm), or memory there with a size (Xmk).
            if(o->kind == OPERAND_MEMORY)
                return letters[0] == 'm' && letters[1] && !o->far &&
                       (!o->mem_size || o->mem_size == size_letters(e, letters + 1)) &&
                       use_memory_n(e, o, size_letters(e, letters + 1));

            if(o->kind != OPERAND_REGISTER || o->cls != CLASS_MASK || !e->vex) return false;

            if(letters[0] == 'r' || (letters[0] == 'p' && !(o->number & 1)))
                e->reg = o->number;
            else if(letters[0] == 'h')
                e->vvvv = o->number;
            else if(letters[0] == 'm')
            {
                e->has_modrm = true;
                e->mod       = 3;
                e->rm        = o->number;
            }
            else
                return false;

            return true;
        case 'Y':
            // Memory with a SIB byte, which AMX's tile loads and stores take: a base or an index register.
            if(o->kind != OPERAND_MEMORY || o->far || o->mem_size || (o->base < 0 && o->index < 0) ||
               o->base == RIP_BASE)
                return false;

            e->force_sib = true;
            return use_memory_n(e, o, 1);
        case 'K':
        {
            // VSIB: dword (Kd) or qword (Kq) indices of dwords, or of qwords with VEX.W; dword indices of qwords fill
            // only an XMM register, other indices set VEX.L.
            if(o->kind != OPERAND_MEMORY || o->far || !o->index_size) return false;
            if(o->mem_size && o->mem_size != (e->w ? 8 : 4)) return false;

            if(e->evex)
            {
                // EVEX: the vector length's indices, or half of it for dword indices of qwords (at least an XMM).
                int full = e->vl, bytes = letters[0] == 'd' && e->w ? (full / 2 < 16 ? 16 : full / 2) : full;

                if(o->index_size != bytes) return false;
            }
            else if(letters[0] == 'd' && e->w)
            {
                if(o->index_size != 16) return false;
            }
            else
            {
                int l = o->index_size == 32;

                if(e->vex_l >= 0 && e->vex_l != l) return false;

                e->vex_l = l;
            }

            if(o->broadcast) return false;

            e->vsib    = true;
            e->disp8_n = e->w ? 8 : 4;
            return use_memory(e, o);
        }
        case 'G':
            return o->kind == OPERAND_REGISTER && o->cls == CLASS_GPR && o->size == bytes && use_register(e, o, 0);
        case 'R':
            return o->kind == OPERAND_REGISTER && o->cls == CLASS_GPR && o->size == bytes && use_register(e, o, 1);
        case 'Z':
            if(o->kind != OPERAND_REGISTER || o->cls != CLASS_GPR || o->size != bytes) return false;

            if(o->high) e->rex_forbidden = true;
            if(o->rex) e->rex_needed = true;
            if(o->number & 8) e->rex |= 1;
            if(o->number & 16) e->b4 = true;

            e->opcode[e->opcode_length - 1] = (uint8_t)((e->opcode[e->opcode_length - 1] & ~7) | (o->number & 7));
            return e->mode == 64 || o->number < 8;
        case 'S':
            return o->kind == OPERAND_REGISTER && o->cls == CLASS_SEGMENT && (e->reg = o->number, true);
        case 'C':
        case 'D':
            if(o->kind != OPERAND_REGISTER || (int)o->cls != (kind == 'C' ? CLASS_CONTROL : CLASS_DEBUG)) return false;

            if(o->number >= 8) e->rex |= 4;

            e->reg = o->number & 7;
            return true;
        case 'V':
            if(!vector_size(e, o, letters)) return false;
            if(o->number & 8) e->rex |= 4;

            e->high_reg = o->number & 16;
            e->reg      = o->number & 7;
            return true;
        case 'H':
        case 'L':
            if(!e->vex || !vector_size(e, o, letters[0] == 'm' ? "x" : letters)) return false;

            // L is the register in the immediate's high four bits.
            if(kind == 'L')
                put_immediate(e, (uint64_t)o->number << 4, 1);
            else
                e->vvvv = o->number;

            return e->mode == 64 || o->number < 8;
        case 'B':
            if(!e->vex || o->kind != OPERAND_REGISTER || o->cls != CLASS_GPR || o->size != bytes) return false;

            e->vvvv = o->number;
            return e->mode == 64 || o->number < 8;
        case 'U':
        case 'W':
            if(o->kind == OPERAND_REGISTER && o->cls == CLASS_XMM)
            {
                if(!vector_size(e, o, letters)) return false;
                if(o->number & 8) e->rex |= 1;
                if(o->number & 16) e->rex |= 2;  // EVEX.X: ModRM.rm's register is 16 higher.

                e->has_modrm = true;
                e->mod       = 3;
                e->rm        = o->number & 7;
                return true;
            }

            // EVEX: one element broadcast, written with its size and {1TOn}, n elements making the operand.
            if(kind == 'W' && e->evex && o->kind == OPERAND_MEMORY && o->broadcast)
            {
                if(!e->broadcast || o->far || o->broadcast * e->broadcast != size_letters(e, letters)) return false;
                if(o->mem_size && o->mem_size != e->broadcast) return false;

                e->b       = true;
                e->disp8_n = e->broadcast;
                return use_memory(e, o);
            }

            if(e->evex)
                return kind == 'W' && o->kind == OPERAND_MEMORY && !o->far &&
                       (!o->mem_size || o->mem_size == size_letters(e, letters)) &&
                       use_memory_n(e, o, size_letters(e, letters));

            if(kind == 'W' && !strcmp(letters, "x") && o->kind == OPERAND_MEMORY && o->mem_size == 32)
            {
                // A YMMWORD operand: 256 bits, VEX only.
                if(!e->vex || e->vex_l == 0) return false;

                e->vex_l = 1;
            }

            return kind == 'W' && o->kind == OPERAND_MEMORY && !o->far &&
                   (!o->mem_size || o->mem_size == size_letters(e, letters)) && use_memory(e, o);
        case 'P':
            return o->kind == OPERAND_REGISTER && o->cls == CLASS_MMX && (e->reg = o->number, true);
        case 'N':
        case 'Q':
            if(o->kind == OPERAND_REGISTER && o->cls == CLASS_MMX)
            {
                e->has_modrm = true;
                e->mod       = 3;
                e->rm        = o->number;
                return true;
            }

            return kind == 'Q' && memory_ok && use_memory(e, o);
        case 'I':
        {
            if(o->kind != OPERAND_IMMEDIATE) return false;

            if(!strcmp(letters, "bs"))
            {
                // A byte sign-extended to the operand size: the value must survive it.
                int64_t v = o->value;

                if(!fits_signed(v, 1))
                {
                    // An unsigned value written for the operand size, such as FFFFFFFF for -1 in 32 bits.
                    uint64_t mask = e->opsize == 64 ? ~0ULL : (1ULL << e->opsize) - 1;

                    if(v < 0 || (uint64_t)v > mask) return false;

                    int64_t as_signed = (int64_t)((uint64_t)v | (v & (int64_t)(1ULL << (e->opsize - 1)) ? ~mask : 0));

                    if(!fits_signed(as_signed, 1)) return false;

                    v = as_signed;
                }

                put_immediate(e, (uint64_t)v, 1);
                return true;
            }

            int n = !strcmp(letters, "v") ? e->opsize / 8 : !strcmp(letters, "z") ? (e->opsize == 16 ? 2 : 4) : bytes;

            // A 64-bit operation's 32-bit immediate is sign-extended: a negative value must fit 32 bits signed, and the
            // 32 bits as DEBUG shows them are taken as they are.
            if(!strcmp(letters, "z") && e->opsize == 64)
            {
                if(!fits_signed(o->value, 4) && !(o->value >= 0 && o->value <= 0xFFFFFFFF)) return false;
            }
            else if(!fits_unsigned_or_signed(o->value, n))
                return false;

            put_immediate(e, (uint64_t)o->value, n);
            return true;
        }
        case 'J':
        {
            if(o->kind != OPERAND_IMMEDIATE) return false;

            e->relative        = true;
            e->relative_size   = !strcmp(letters, "b") ? 1 : (e->opsize == 16 ? 2 : 4);
            e->relative_target = (uint64_t)o->value;
            (void)address;
            return true;
        }
        case 'O':
        {
            if(o->kind != OPERAND_MEMORY || o->base >= 0 || o->index >= 0 || o->far) return false;
            if(o->mem_size && o->mem_size != bytes) return false;

            int n = e->mode == 64 ? 8 : e->mode / 8;

            put_immediate(e, (uint64_t)o->displacement, n);
            e->address_size = e->mode;
            e->segment      = o->segment;
            return true;
        }
        case 'A':
            if(o->kind != OPERAND_FAR || !fits_unsigned_or_signed(o->value, e->opsize == 16 ? 2 : 4)) return false;

            put_immediate(e, (uint64_t)o->value, e->opsize == 16 ? 2 : 4);
            put_immediate(e, o->selector, 2);
            return true;
        default:
            break;
    }

    (void)all;
    (void)count;
    return false;
}

/** The bytes of an encoding into @p out: its length, 0 when it cannot be. */
static size_t emit(encoding *e, uint64_t address, uint8_t *out)
{
    uint8_t bytes[32];
    size_t  n    = 0;
    bool    rex2 = false;  ///< REX2 with M0: the opcode's 0F is not written.

    static const uint8_t segment_prefixes[] = {0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65};

    if(e->segment >= 0) bytes[n++] = segment_prefixes[e->segment];

    for(int i = 0; i < e->prefix_count; i++) bytes[n++] = e->prefixes[i];

    // The operand and address size prefixes.
    int default_opsize = e->mode == 16 ? 16 : 32;

    if(!e->vex && e->opsize == 16 && default_opsize == 32) bytes[n++] = 0x66;
    if(!e->vex && e->opsize == 32 && default_opsize == 16) bytes[n++] = 0x66;

    if(e->address_size && e->address_size != e->mode && !(e->mode == 64 && e->address_size == 64)) bytes[n++] = 0x67;

    if(e->evex)
    {
        int r = e->rex >> 2 & 1, x = e->rex >> 1 & 1, b = e->rex & 1, w = e->rex >> 3 & 1;

        // Outside 64-bit code there are eight registers of each kind.
        if(e->mode != 64 && (r || x || b || e->high_reg || e->x4 || e->b4 || e->vvvv > 7)) return 0;

        bytes[n++] = 0x62;
        bytes[n++] = (uint8_t)(!r << 7 | !x << 6 | !b << 5 | !e->high_reg << 4 | e->b4 << 3 | e->vex_map);
        bytes[n++] = (uint8_t)(w << 7 | (~e->vvvv & 15) << 3 | !e->x4 << 2 | e->vex_pp);
        if(e->apx && e->condition >= 0)
            bytes[n++] = (uint8_t)(e->condition & 15);
        else
            bytes[n++] = (uint8_t)(e->zero << 7 | (e->vex_l & 3) << 5 | e->b << 4 | !(e->vvvv & 16) << 3 | e->aaa);
        bytes[n++] = e->opcode[e->opcode_length - 1];
    }
    else if(e->vex)
    {
        int r = e->rex >> 2 & 1, x = e->rex >> 1 & 1, b = e->rex & 1, w = e->rex >> 3 & 1;
        int v = (~e->vvvv & 15) << 3 | (e->vex_l == 1) << 2 | e->vex_pp;

        // VEX has sixteen registers of each kind.
        if(e->high_reg || e->x4 || e->b4 || e->vvvv > 15) return 0;

        if(e->vex_map == 1 && !x && !b && !w)
        {
            bytes[n++] = 0xC5;
            bytes[n++] = (uint8_t)(!r << 7 | v);
        }
        else
        {
            // AMD's XOP maps (8 and up) follow 8F instead.
            bytes[n++] = e->vex_map >= 8 ? 0x8F : 0xC4;
            bytes[n++] = (uint8_t)(!r << 7 | !x << 6 | !b << 5 | e->vex_map);
            bytes[n++] = (uint8_t)(w << 7 | v);
        }

        bytes[n++] = e->opcode[e->opcode_length - 1];
    }
    // APX's REX2, for R16 to R31: the one-byte map or the 0F one, without the opcodes that take none.
    else if(e->high_reg || e->x4 || e->b4)
    {
        bool    map1 = e->opcode_length == 2 && e->opcode[0] == 0x0F;
        uint8_t op   = e->opcode[e->opcode_length - 1];

        if(e->rex_forbidden || e->mode != 64 || e->opcode_length > 2 || (e->opcode_length == 2 && !map1)) return 0;
        if(map1 && (op == 0x38 || op == 0x3A || (op >= 0x80 && op <= 0x8F) || (op >= 0x20 && op <= 0x23))) return 0;
        if(!map1 && ((op & 0xF0) == 0x40 || (op & 0xF0) == 0x70 || (op >= 0xA0 && op <= 0xA3) ||
                     (op >= 0xE0 && op <= 0xE3) || op == 0xE8 || op == 0xE9))
            return 0;

        bytes[n++] = 0xD5;
        bytes[n++] = (uint8_t)(map1 << 7 | e->high_reg << 6 | e->x4 << 5 | e->b4 << 4 | (e->rex & 15));
        rex2       = map1;
    }
    // Mandatory SSE prefixes go after the others, right before REX.
    else if(e->rex || e->rex_needed)
    {
        if(e->rex_forbidden || e->mode != 64) return 0;

        bytes[n++] = (uint8_t)(0x40 | e->rex);
    }

    // REX2.M0 stands for the 0F.
    if(!e->vex)
        for(int i = rex2 ? 1 : 0; i < e->opcode_length; i++) bytes[n++] = e->opcode[i];

    // An address too far for RIP-relative: absolute, through a SIB with no base and no index.
    if(e->rip_relative)
    {
        size_t  total  = n + 1 + 4 + (size_t)e->immediate_length + (e->relative ? (size_t)e->relative_size : 0);
        int64_t offset = (int64_t)(e->rip_target - (address + total));

        if(!fits_signed(offset, 4))
        {
            if(!fits_signed((int64_t)e->rip_target, 4)) return 0;

            e->rip_relative = false;
            e->rm           = 4;
            e->has_sib      = true;
            e->sib          = 0x25;
            e->displacement = (int64_t)e->rip_target;
        }
    }

    if(e->has_modrm)
    {
        bytes[n++] = (uint8_t)(e->mod << 6 | e->reg << 3 | e->rm);

        if(e->has_sib) bytes[n++] = e->sib;
    }

    size_t displacement_at = n;

    for(int i = 0; i < e->displacement_size; i++) bytes[n++] = (uint8_t)((uint64_t)e->displacement >> (8 * i));

    for(int i = 0; i < e->immediate_length; i++) bytes[n++] = e->immediate[i];

    if(e->relative)
    {
        uint64_t end    = address + n + (size_t)e->relative_size;
        int64_t  offset = (int64_t)(e->relative_target - end);

        if(e->relative_size < 8 && !fits_signed(offset, e->relative_size))
        {
            // 16-bit code wraps round its segment, 32-bit code round 4 GiB.
            if(!(e->mode == 16 && e->relative_size == 2) && !(e->mode == 32 && e->relative_size == 4)) return 0;
        }

        for(int i = 0; i < e->relative_size; i++) bytes[n++] = (uint8_t)((uint64_t)offset >> (8 * i));
    }

    if(e->rip_relative)
    {
        int64_t offset = (int64_t)(e->rip_target - (address + n));

        if(!fits_signed(offset, 4)) return 0;

        for(int i = 0; i < 4; i++) bytes[displacement_at + (size_t)i] = (uint8_t)((uint64_t)offset >> (8 * i));
    }

    if(n > X86_MAX_LENGTH) return 0;

    memcpy(out, bytes, n);
    return n;
}

// ----- Candidates

typedef struct
{
    const char *text;     ///< The table entry.
    const char *inherit;  ///< The group opcode's entry, for members without operands.
    uint8_t     opcode[3];
    int         opcode_length;
    int         prefix;  ///< Mandatory prefix: 0, 0x66, 0xF3 or 0xF2.
    int         reg;     ///< ModRM.reg of a group member, or -1.
    int         modrm;   ///< A whole fixed ModRM (x87 and special register forms), or -1.
    int         form;    ///< 0 any, 1 memory only, 2 register only.
    bool        vex;     ///< A VEX instruction, of this map; prefix is then its pp.
    bool        evex;    ///< An EVEX one, as VEX.
    int         vex_map;
    bool        apx;  ///< APX's map 4, with EVEX.ND, NF and the condition of CCMPcc and CTESTcc.
    bool        nd, nf;
    int         condition;
} candidate;

typedef struct
{
    const char *mnemonic;
    operand    *operands;
    int         count;
    int         mode;
    uint64_t    address;
    uint8_t     prefixes[4];
    int         prefix_count;
    uint8_t     best[X86_MAX_LENGTH];
    size_t      best_length;

    // EVEX's marks, from the operands: they need an EVEX instruction.
    int  mask;
    bool zero;
    int  rounding;  ///< -1 for none, 0 to 3 {RN-SAE} to {RZ-SAE}, 4 {SAE}.
    bool broadcast;
    bool evex_pass;  ///< The candidates being tried are EVEX's.
    bool apx_pass;   ///< They are APX's map 4.
    bool nf;         ///< {NF} came before the mnemonic.
    int  dfv;        ///< {DFV=...}'s flags, OF SF ZF CF, or -1.
} search;

/** Splits "NAME|OPERANDS|FLAGS". */
static void split(const char *text, const char *inherit, char *name, char *operands, char *flags)
{
    const char *bar = strchr(text, '|');

    operands[0] = flags[0] = '\0';

    if(!bar)
    {
        snprintf(name, 48, "%s", text);

        if(inherit) split(inherit, NULL, (char[48]){0}, operands, flags);

        return;
    }

    snprintf(name, 48, "%.*s", (int)(bar - text), text);

    const char *second = strchr(bar + 1, '|');

    if(second)
    {
        snprintf(operands, 48, "%.*s", (int)(second - bar - 1), bar + 1);
        snprintf(flags, 32, "%s", second + 1);
    }
    else
        snprintf(operands, 48, "%s", bar + 1);

    if(inherit && !operands[0] && bar[1] == '|')
    {
        char unused_flags[32];

        split(inherit, NULL, (char[48]){0}, operands, unused_flags);
    }
}

/** Whether the mnemonic names this entry at this operand size; @p rex_w gets what "A^B" needs. */
static bool name_matches(const char *pattern, const char *mnemonic, int *opsize, int *address_size, int *form,
                         int *rex_w)
{
    char name[48];
    bool by_address = pattern[0] == '@';

    snprintf(name, sizeof(name), "%s", by_address ? pattern + 1 : pattern);

    // "A~B": A for memory, B for registers.
    char *tilde = strchr(name, '~');

    if(tilde)
    {
        *tilde = '\0';

        if(!strcmp(mnemonic, name))
        {
            *form = 1;
            return true;
        }

        if(!strcmp(mnemonic, tilde + 1))
        {
            *form = 2;
            return true;
        }

        return false;
    }

    // "A^B": A without REX.W, B with it.
    char *caret = strchr(name, '^');

    if(caret)
    {
        *caret = '\0';

        if(!strcmp(mnemonic, name))
        {
            *rex_w = 0;
            return true;
        }

        if(!strcmp(mnemonic, caret + 1))
        {
            *rex_w = 1;
            return true;
        }

        return false;
    }

    // "A/B/C": by size.
    char    *parts[3];
    unsigned count = 0;

    for(char *p = name; p && count < 3;)
    {
        parts[count++] = p;
        p              = strchr(p, '/');

        if(p) *p++ = '\0';
    }

    if(count == 1) return !strcmp(mnemonic, name);

    static const int sizes[] = {16, 32, 64};

    for(unsigned i = 0; i < 3; i++)
    {
        const char *choice = parts[i < count ? i : count - 1];

        if(!strcmp(mnemonic, choice))
        {
            // The first size that has this name.
            if(by_address)
                *address_size = sizes[i];
            else
                *opsize = sizes[i];

            return true;
        }
    }

    return false;
}

static void try_written(search *s, const candidate *c)
{
    char name[48], operands[48], flags[32];

    split(c->text, c->inherit, name, operands, flags);

    int wanted_opsize = 0, wanted_address = 0, form = c->form, rex_w = -1;

    if(!name_matches(name, s->mnemonic, &wanted_opsize, &wanted_address, &form, &rex_w)) return;

    if(s->mode == 64 && strstr(flags, "i64")) return;
    if(s->mode != 64 && strstr(flags, "o64")) return;

    // The table's operands.
    char copy[48], *specs[4];
    int  count = 0;

    snprintf(copy, sizeof(copy), "%s", operands);

    for(char *t = strtok(copy, ","); t && count < 4; t = strtok(NULL, ",")) specs[count++] = t;

    // VMOVSS and VMOVSD have VEX.vvvv's register only between registers: without it, the memory form.
    if(count == s->count + 1)
    {
        int at = -1;

        for(int i = 0; i < count; i++)
            if(!strcmp(specs[i], "Hm")) at = i;

        if(at < 0) return;

        for(int i = at; i + 1 < count; i++) specs[i] = specs[i + 1];

        count--;
        form = 1;
    }

    if(count != s->count) return;

    // EVEX's marks need an EVEX instruction that takes them: the opmask (nk takes none, km needs one, nz cannot
    // zero), rounding (er) or SAE (sae) between registers, a broadcast (b2, b4, b8, bw).
    bool rounding = s->rounding >= 0;

    if(!c->evex && (s->mask || s->zero || rounding || s->broadcast)) return;

    // APX's {NF} and {DFV=...} need map 4's instructions that take them; CFCMOVcc and CCMPcc carry NF themselves.
    // APX's EVEX forms of VEX instructions (apx) take NF where they have it (nf).
    bool apx_entry = c->apx || (c->evex && strstr(flags, "apx"));

    if(apx_entry)
    {
        bool own_nf = strstr(flags, "cc") || strstr(flags, "cf");

        if(s->mode != 64 || s->mask || s->zero || rounding || s->broadcast) return;
        if(c->apx ? (own_nf ? s->nf : s->nf != c->nf) : s->nf && !strstr(flags, "nf")) return;
        if(!strstr(flags, "cc") && s->dfv >= 0) return;
    }
    else if(s->nf || s->dfv >= 0)
        return;

    if(c->evex)
    {
        if(s->mask && strstr(flags, "nk")) return;
        if(!s->mask && strstr(flags, "km")) return;
        if(s->zero && strstr(flags, "nz")) return;
        if(rounding && !strstr(flags, s->rounding == 4 ? "sae" : "er")) return;

        for(int i = 0; rounding && i < s->count; i++)
            if(s->operands[i].kind == OPERAND_MEMORY) return;
    }

    int broadcast = strstr(flags, "b2") ? 2 : strstr(flags, "b4") ? 4 : strstr(flags, "b8") ? 8 : 0;
    int element   = strstr(flags, "e1")   ? 1
                    : strstr(flags, "e2") ? 2
                    : strstr(flags, "e4") ? 4
                    : strstr(flags, "e8") ? 8
                                          : 0;

    // Every operand size the entry may run at.
    static const int sizes[] = {16, 32, 64};

    for(int k = 0; k < 3; k++)
    {
        int  opsize  = sizes[k];
        bool matched = false;

        if(wanted_opsize && opsize != wanted_opsize) continue;
        if(s->mode != 64 && opsize == 64) continue;
        if(s->mode == 64 && strstr(flags, "f64") && opsize != 64) continue;
        if(s->mode == 64 && strstr(flags, "d64") && opsize == 32) continue;
        if(rex_w == 1 && opsize != 64 && !c->vex) continue;
        if(c->vex && (strstr(flags, "w0") || strstr(flags, "sw")) && opsize == 64) continue;
        if(rex_w == 0 && opsize == 64) continue;

        // An SSE form with a 66 prefix has no operand size of its own, nor have VEX instructions 16-bit ones; map 4's
        // 66 forms of v-sized entries are their 16-bit forms.
        if(c->apx)
        {
            if((strstr(flags, "v16") != NULL) != (opsize == 16)) continue;
        }
        else if((c->prefix == 0x66 || c->vex) && opsize == 16)
            continue;

        // EVEX: each vector length the entry takes, or the rounding in EVEX.L'L; {SAE} leaves it 0. Others: one pass.
        int first = -1, last = -1;

        if(c->evex)
        {
            first = strstr(flags, "lz") ? 2 : strstr(flags, "ly") ? 1 : 0;
            last  = strstr(flags, "l0") ? 0 : 2;

            if(rounding) first = last = s->rounding == 4 ? 0 : s->rounding;
            if(apx_entry) first = last = 0;
        }

        for(int ll = first; ll <= last; ll++)
        {
            encoding e = {.mode = s->mode, .opsize = opsize, .reg = c->reg >= 0 ? c->reg : 0, .segment = -1};

            memcpy(e.opcode, c->opcode, sizeof(e.opcode));
            e.opcode_length = c->opcode_length;

            for(int i = 0; i < s->prefix_count; i++) e.prefixes[e.prefix_count++] = s->prefixes[i];

            if(c->vex)
            {
                e.vex     = true;
                e.vex_map = c->vex_map;
                e.vex_pp  = c->prefix == 0x66 ? 1 : c->prefix == 0xF3 ? 2 : c->prefix == 0xF2 ? 3 : 0;
            }
            else if(c->prefix)
                e.prefixes[e.prefix_count++] = (uint8_t)c->prefix;

            e.vex_l     = c->evex ? ll : -1;
            e.w         = rex_w == 1 || (c->vex && strstr(flags, "w1"));
            e.evex      = c->evex;
            e.vl        = rounding ? 64 : 16 << (ll < 0 ? 0 : ll);
            e.aaa       = s->mask;
            e.zero      = s->zero;
            e.b         = s->rounding >= 0;
            e.element   = element;
            e.apx       = apx_entry;
            e.condition = -1;

            if(apx_entry && !c->apx)
            {
                e.b   = false;
                e.aaa = s->nf ? 4 : 0;
            }

            // Map 4's P2: ND and NF, or the condition, with the default flags in vvvv as they are.
            if(c->apx)
            {
                e.b   = c->nd;
                e.aaa = c->nf ? 4 : 0;

                if(strstr(flags, "cc"))
                {
                    e.condition = c->condition;
                    e.vvvv      = ~(s->dfv < 0 ? 0 : s->dfv) & 15;
                }
            }
            e.broadcast = strstr(flags, "bw") ? (e.w ? 8 : 4) : broadcast;

            // l1: VEX.L must be set, which no operand says (the opmask instructions of two sources).
            if(c->vex && !c->evex && strstr(flags, "l1")) e.vex_l = 1;

            if(c->modrm >= 0)
            {
                e.has_modrm = true;
                e.mod       = c->modrm >> 6;
                e.reg       = c->modrm >> 3 & 7;
                e.rm        = c->modrm & 7;
            }

            bool ok = true;

            for(int i = 0; i < count && ok; i++)
                ok = match(&e, specs[i], &s->operands[i], s->operands, count, s->address);

            if(!ok) continue;

            // x87 register forms: ST(i) went into rm, the rest of ModRM is the table's.
            if(c->reg < 0 && c->modrm >= 0 && (c->modrm >> 6) == 3) e.mod = 3;

            // A group member, or an instruction with ModRM but no operand that sets it.
            if(c->reg >= 0 || strpbrk(operands, "EGMRSCDVWUPQNKTYX"))
                e.has_modrm = e.has_modrm || c->reg >= 0 || c->modrm >= 0;

            // VZEROUPPER and VZEROALL differ by VEX.L, not by a ModRM.
            if(c->vex && !operands[0] && form)
            {
                e.vex_l = form == 2;
                form    = 0;
            }

            if(c->vex && !c->evex && strstr(flags, "l0") && e.vex_l == 1) continue;

            // Zeroing cannot apply to a store to memory.
            if(s->zero && specs[0][0] != 'V' && specs[0][0] != 'X' && e.mod != 3) continue;
            if(form == 1 && e.mod == 3) continue;
            if(form == 2 && e.mod != 3) continue;

            // REX.W for 64-bit operands, except where 64 is the default.
            bool default64 = s->mode == 64 && (strstr(flags, "d64") || strstr(flags, "f64"));

            if(opsize == 64 && !default64 && (c->prefix != 0x66 || c->vex)) e.rex |= 8;
            if(rex_w == 1 || (c->vex && strstr(flags, "w1"))) e.rex |= 8;

            // Instructions without operands that differ only by size: the 66 prefix or REX.W chose them.
            if(c->prefix == 0x66) e.opsize = s->mode == 16 ? 16 : 32;

            // A memory operand needs ModRM; one that set none fills it from the address.
            if(wanted_address && e.address_size == 0) e.address_size = wanted_address;

            uint8_t bytes[X86_MAX_LENGTH];
            size_t  n = emit(&e, s->address, bytes);

            if(n && (!s->best_length || n < s->best_length))
            {
                memcpy(s->best, bytes, n);
                s->best_length = n;
            }

            matched = true;
        }

        // A name that gave its size is done at that size.
        if(wanted_opsize && matched) break;
    }
}

static void try_candidate(search *s, const candidate *c)
{
    try_written(s, c);

    char name[48], operands[48], flags[32];

    split(c->text, c->inherit, name, operands, flags);

    // sw: with VEX.W set the last two operands trade places. The entry is tried as written with VEX.W clear, then
    // here with them swapped as a w1 entry, which a form as short does not replace.
    char *sw   = strstr(flags, "sw");
    char *last = strrchr(operands, ',');

    if(c->vex && sw && last && last != strchr(operands, ','))
    {
        char *before = last;

        while(before[-1] != ',') before--;

        char text[128], swapped_flags[32];

        snprintf(swapped_flags, sizeof(swapped_flags), "%s", flags);
        memcpy(swapped_flags + (sw - flags), "w1", 2);
        snprintf(text, sizeof(text), "%s|%.*s%s,%.*s|%s", name, (int)(before - operands), operands, last + 1,
                 (int)(last - before), before, swapped_flags);

        candidate swapped = *c;

        swapped.text    = text;
        swapped.inherit = NULL;
        try_written(s, &swapped);
    }
}

static void try_entry(search *s, const char *text, const uint8_t *opcode, int length, int prefix)
{
    if(!text) return;

    candidate c = {.text = text, .opcode_length = length, .prefix = prefix, .reg = -1, .modrm = -1};

    memcpy(c.opcode, opcode, (size_t)length);

    if(text[0] == '%') return;

    if(text[0] == '$')
    {
        const x86_sse   *forms      = &x86_sse_forms[strtoul(text + 1, NULL, 10)];
        static const int prefixes[] = {0, 0x66, 0xF3, 0xF2};

        for(int i = 0; i < 4; i++) try_entry(s, forms->forms[i], opcode, length, prefixes[i]);

        return;
    }

    if(text[0] == '#')
    {
        const x86_group *g = &x86_groups[strtoul(text + 1, NULL, 10)];

        for(int reg = 0; reg < 8; reg++)
        {
            const char *member = g->memory[reg];

            if(member)
            {
                if(member[0] == '$') continue;

                candidate m = c;

                m.text    = member;
                m.inherit = text;
                m.reg     = reg;
                m.form    = g->registers[reg] ? 1 : 0;
                try_candidate(s, &m);
            }

            const char *registers = g->registers[reg];

            if(!registers) continue;

            if(registers[0] == '!')
            {
                for(int rm = 0; rm < 8; rm++)
                {
                    const char *special = x86_special[strtoul(registers + 1, NULL, 10)][rm];

                    if(!special) continue;

                    candidate m = c;

                    m.text  = special;
                    m.modrm = 0xC0 | reg << 3 | rm;
                    try_candidate(s, &m);
                }

                continue;
            }

            if(registers[0] == '$')
            {
                const x86_sse   *forms      = &x86_sse_forms[strtoul(registers + 1, NULL, 10)];
                static const int prefixes[] = {0, 0x66, 0xF3, 0xF2};

                for(int i = 0; i < 4; i++)
                {
                    if(!forms->forms[i]) continue;

                    candidate m = c;

                    m.text   = forms->forms[i];
                    m.reg    = reg;
                    m.prefix = prefixes[i];
                    m.form   = 2;
                    try_candidate(s, &m);
                }

                continue;
            }

            candidate m = c;

            // A register form: mod 3, with rm from its operand, or 0 when it has none (LFENCE is 0F AE E8).
            m.text    = registers;
            m.inherit = text;
            m.reg     = reg;
            m.modrm   = 0xC0 | reg << 3;
            m.form    = 2;
            try_candidate(s, &m);
        }

        return;
    }

    try_candidate(s, &c);
}

/** One VEX candidate: @p text as it is, or made into its AVX form from the SSE entry when @p derive. */
static void try_vex_form(search *s, const char *text, int map, int opcode, int prefix, int reg, int modrm, int form,
                         bool derive)
{
    static char vexed[96];

    if(!text) return;

    // "&n": the forms for VEX.W or EVEX.W clear and set, which their flags say.
    if(text[0] == '&')
    {
        const char *const *forms = x86_wforms[strtoul(text + 1, NULL, 10)];

        try_vex_form(s, forms[0], map, opcode, prefix, reg, modrm, form, derive);
        try_vex_form(s, forms[1], map, opcode, prefix, reg, modrm, form, derive);
        return;
    }

    if(derive)
    {
        if(!x86_vexify(text, vexed, sizeof(vexed))) return;

        text = vexed;
    }

    // APX's map 4: each form for ND, NF and the condition.
    if(s->apx_pass)
    {
        for(int nd = 0; nd < 2; nd++)
            for(int nf = 0; nf < 2; nf++)
                for(int condition = 0; condition < 16; condition++)
                {
                    char apx_text[160];

                    if(condition && !strstr(text, "|cc")) break;
                    if(!x86_apx_form(text, nd, nf, condition | (nf ? 4 : 0), apx_text, sizeof(apx_text))) continue;
                    if(strstr(apx_text, "|cc") && (condition & 4) != (nf ? 4 : 0)) continue;

                    candidate c = {.text          = apx_text,
                                   .opcode        = {(uint8_t)opcode},
                                   .opcode_length = 1,
                                   .prefix        = prefix,
                                   .reg           = reg,
                                   .modrm         = modrm >= 0              ? modrm
                                                    : form == 2 && reg >= 0 ? 0xC0 | reg << 3
                                                                            : -1,
                                   .form          = form,
                                   .vex           = true,
                                   .evex          = true,
                                   .vex_map       = 4,
                                   .apx           = true,
                                   .nd            = nd,
                                   .nf            = nf,
                                   .condition     = condition | (nf ? 4 : 0)};

                    try_candidate(s, &c);
                }

        return;
    }

    candidate c = {.text          = text,
                   .opcode        = {(uint8_t)opcode},
                   .opcode_length = 1,
                   .prefix        = prefix,
                   .reg           = reg,
                   .modrm         = modrm >= 0              ? modrm
                                    : form == 2 && reg >= 0 ? 0xC0 | reg << 3
                                                            : -1,
                   .form          = form,
                   .vex           = true,
                   .evex          = s->evex_pass,
                   .vex_map       = map};

    try_candidate(s, &c);
}

/** A VEX or XOP table entry with the pp prefix @p prefix: its SSE forms, group members and special forms. */
static void try_vex_entry(search *s, const char *text, int map, int opcode, int prefix, bool derive)
{
    static const int prefixes[] = {0, 0x66, 0xF3, 0xF2};

    if(!text || text[0] == '%') return;

    if(text[0] == '$')
    {
        const x86_sse *forms = &x86_sse_forms[strtoul(text + 1, NULL, 10)];

        for(int i = 0; i < 4; i++) try_vex_entry(s, forms->forms[i], map, opcode, prefixes[i], derive);

        return;
    }

    if(text[0] == '#')
    {
        const x86_group *g = &x86_groups[strtoul(text + 1, NULL, 10)];

        for(int reg = 0; reg < 8; reg++)
        {
            if(g->memory[reg] && g->memory[reg][0] != '$')
                try_vex_form(s, g->memory[reg], map, opcode, prefix, reg, -1, g->registers[reg] ? 1 : 0, derive);

            const char *registers = g->registers[reg];

            if(!registers) continue;

            // Forms of their own by ModRM.rm (TILERELEASE, TILEZERO).
            if(registers[0] == '!')
            {
                for(int rm = 0; rm < 8; rm++)
                    try_vex_form(s, x86_special[strtoul(registers + 1, NULL, 10)][rm], map, opcode, prefix, reg,
                                 0xC0 | reg << 3 | rm, 0, derive);

                continue;
            }

            // A register form of its own: LLWPCB and SLWPCB.
            if(registers[0] != '$')
            {
                try_vex_form(s, registers, map, opcode, prefix, reg, -1, 2, derive);
                continue;
            }

            const x86_sse *forms = &x86_sse_forms[strtoul(registers + 1, NULL, 10)];

            for(int i = 0; i < 4; i++) try_vex_form(s, forms->forms[i], map, opcode, prefixes[i], reg, -1, 2, derive);
        }

        return;
    }

    try_vex_form(s, text, map, opcode, prefix, -1, -1, 0, derive);
}

/** The VEX instructions: their own, then the SSE ones in their AVX form. */
static void try_all_vex(search *s)
{
    if(s->mnemonic[0] != 'V' && !strpbrk(s->mnemonic, "ABKMPRST")) return;

    for(int map = 8; map <= 10; map++)
        for(int op = 0; op < 256; op++) try_vex_entry(s, x86_xop[map - 8][op], map, op, 0, false);

    for(int map = 1; map <= 3; map++)
        for(int op = 0; op < 256; op++)
        {
            const char *own = x86_vex_only[map - 1][op];

            if(own)
            {
                try_vex_entry(s, own, map, op, 0, false);
                continue;
            }

            const char *legacy = map == 1 ? x86_two_byte[op] : map == 2 ? x86_three_byte_38[op] : x86_three_byte_3a[op];

            try_vex_entry(s, legacy, map, op, 0, true);
        }
}

/** APX's map 4, in 64-bit code: legacy instructions with a new data destination, without flags, CCMPcc and the rest. */
static void try_all_apx(search *s)
{
    if(s->mode != 64) return;

    s->apx_pass = true;

    for(int op = 0; op < 256; op++) try_vex_entry(s, x86_apx[op], 4, op, 0, false);

    s->apx_pass = false;
}

/** The EVEX instructions, tried only when nothing shorter fits, as their marks or registers need them. */
static void try_all_evex(search *s)
{
    static const int maps[] = {1, 2, 3, 5, 6};

    if(s->mnemonic[0] != 'V' && !strpbrk(s->mnemonic, "ABKMPRST")) return;

    s->evex_pass = true;

    for(int i = 0; i < 5; i++)
        for(int op = 0; op < 256; op++) try_vex_entry(s, x86_evex[i][op], maps[i], op, 0, false);

    s->evex_pass = false;
}

static void try_all(search *s)
{
    try_all_vex(s);

    for(int op = 0; op < 256; op++)
    {
        uint8_t code[3] = {(uint8_t)op};

        try_entry(s, x86_one_byte[op], code, 1, 0);

        code[0] = 0x0F;
        code[1] = (uint8_t)op;
        try_entry(s, x86_two_byte[op], code, 2, 0);

        code[1] = 0x38;
        code[2] = (uint8_t)op;
        try_entry(s, x86_three_byte_38[op], code, 3, 0);

        code[1] = 0x3A;
        try_entry(s, x86_three_byte_3a[op], code, 3, 0);
    }

    // The x87.
    for(int op = 0; op < 8; op++)
    {
        uint8_t code[1] = {(uint8_t)(0xD8 + op)};

        for(int reg = 0; reg < 8; reg++)
        {
            candidate c = {.text = x86_fpu_memory[op][reg], .opcode_length = 1, .reg = reg, .modrm = -1, .form = 1};

            memcpy(c.opcode, code, 1);

            if(c.text) try_candidate(s, &c);
        }

        for(int i = 0; i < 64; i++)
        {
            const char *text = x86_fpu_register[op][i];

            // ST(i) forms are tried once, with rm from the operand.
            if(!text || (i & 7 && strstr(text, "STi"))) continue;

            candidate c = {.text = text, .opcode_length = 1, .reg = -1, .modrm = 0xC0 + i, .form = 2};

            memcpy(c.opcode, code, 1);
            try_candidate(s, &c);
        }
    }

    // What the decoder handles apart.
    static const uint8_t movsxd[] = {0x63}, pause[] = {0x90};

    if(s->mode == 64) try_entry(s, "MOVSXD|Gv,Ed", movsxd, 1, 0);

    try_entry(s, "PAUSE|", pause, 1, 0xF3);

    if(!s->best_length) try_all_evex(s);
    if(!s->best_length) try_all_apx(s);
}

// ----- DB, DW, DD, DQ

static size_t data(const char *list, int size, uint8_t *out, size_t capacity, const char **error)
{
    size_t n = 0;

    for(const char *p = list; *p;)
    {
        while(*p == ' ' || *p == ',') p++;

        if(!*p) break;

        if(*p == '"' || *p == '\'')
        {
            char quote = *p++;

            while(*p && *p != quote)
            {
                if(n >= capacity)
                {
                    *error = "Too many bytes";
                    return 0;
                }

                out[n++] = (uint8_t)*p++;
            }

            if(*p == quote) p++;

            continue;
        }

        char item[32];
        int  length = 0;

        while(*p && *p != ',' && *p != ' ' && length < 31) item[length++] = *p++;

        item[length] = '\0';

        int64_t value;
        bool    sign;

        upper(item);

        if(!parse_number(item, &value, &sign) || !fits_unsigned_or_signed(value, size))
        {
            *error = "Invalid number";
            return 0;
        }

        for(int i = 0; i < size; i++)
        {
            if(n >= capacity)
            {
                *error = "Too many bytes";
                return 0;
            }

            out[n++] = (uint8_t)((uint64_t)value >> (8 * i));
        }
    }

    if(!n) *error = "Nothing to assemble";

    return n;
}

size_t x86_assemble(const char *text, uint64_t address, int mode, uint8_t *out, size_t capacity, const char **error)
{
    char line[256];

    *error = "Invalid instruction";
    snprintf(line, sizeof(line), "%s", text);

    char *p = trim(line);

    // DB and the rest take their list as written: strings keep their case.
    char head[4] = {0};

    for(int i = 0; i < 3 && p[i]; i++) head[i] = (char)toupper((unsigned char)p[i]);

    if(head[0] == 'D' && strchr("BWDQ", head[1]) && (head[2] == ' ' || head[2] == '\0' || head[2] == '\t'))
    {
        static const char letters[] = "BWDQ";
        int               size      = 1 << (strchr(letters, head[1]) - letters);

        return data(p + 2, size, out, capacity, error);
    }

    upper(p);

    search s = {.mode = mode, .address = address, .dfv = -1};

    // APX's {NF}: no flags.
    if(!strncmp(p, "{NF}", 4))
    {
        s.nf = true;
        p    = trim(p + 4);
    }

    // Prefixes written before the instruction.
    for(;;)
    {
        static const struct
        {
            const char *word;
            uint8_t     byte;
        } prefixes[] = {
            { "LOCK", 0xF0},
            {"REPNZ", 0xF2},
            {"REPNE", 0xF2},
            { "REPZ", 0xF3},
            { "REPE", 0xF3},
            {  "REP", 0xF3},
        };

        bool found = false;

        for(unsigned i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]) && !found; i++)
        {
            size_t n = strlen(prefixes[i].word);

            if(!strncmp(p, prefixes[i].word, n) && (p[n] == ' ' || p[n] == '\t' || !p[n]))
            {
                if(s.prefix_count < 4) s.prefixes[s.prefix_count++] = prefixes[i].byte;

                p     = trim(p + n);
                found = true;
            }
        }

        if(!found) break;
    }

    // A prefix alone.
    if(!*p && s.prefix_count)
    {
        memcpy(out, s.prefixes, (size_t)s.prefix_count);
        return (size_t)s.prefix_count;
    }

    char *mnemonic = p;

    while(*p && *p != ' ' && *p != '\t') p++;

    if(*p) *p++ = '\0';

    // DEBUG's synonyms.
    static const char *const synonyms[][2] = {
        {    "JE",     "JZ"},
        {   "JNE",    "JNZ"},
        {    "JC",     "JB"},
        {  "JNAE",     "JB"},
        {   "JNC",    "JNB"},
        {   "JAE",    "JNB"},
        {   "JNA",    "JBE"},
        {  "JNBE",     "JA"},
        {    "JP",    "JPE"},
        {   "JNP",    "JPO"},
        {  "JNGE",     "JL"},
        {   "JNL",    "JGE"},
        {   "JNG",    "JLE"},
        {  "JNLE",     "JG"},
        {  "SETE",   "SETZ"},
        { "SETNE",  "SETNZ"},
        { "LOOPE",  "LOOPZ"},
        {"LOOPNE", "LOOPNZ"},
        {   "SAL",    "SHL"},
        {  "INT3",    "INT"},
        {  "RETN",    "RET"},
        { "XLATB",   "XLAT"},
        { "FWAIT",   "WAIT"},
    };

    for(unsigned i = 0; i < sizeof(synonyms) / sizeof(synonyms[0]); i++)
        if(!strcmp(mnemonic, synonyms[i][0])) mnemonic = (char *)synonyms[i][1];

    s.mnemonic = mnemonic;

    // The operands, split at commas outside brackets.
    operand operands[5];
    int     count = 0;
    char   *rest  = trim(p);

    // CCMPcc's and CTESTcc's default flags: {DFV=OF,SF,ZF,CF}, any of them.
    if(!strncmp(rest, "{DFV=", 5))
    {
        char *close = strchr(rest, '}');

        if(!close) return 0;

        *close = '\0';
        s.dfv  = 0;

        for(char *flag = strtok(rest + 5, ","); flag; flag = strtok(NULL, ","))
        {
            static const char *const names[] = {"CF", "ZF", "SF", "OF"};
            int                      bit     = -1;

            flag = trim(flag);

            for(int i = 0; i < 4; i++)
                if(!strcmp(flag, names[i])) bit = i;

            if(bit < 0) return 0;

            s.dfv |= 1 << bit;
        }

        rest = trim(close + 1);
    }

    // SHORT and NEAR are hints DEBUG takes; the shortest form is chosen anyway.
    if(!strncmp(rest, "SHORT ", 6)) rest = trim(rest + 6);
    if(!strncmp(rest, "NEAR ", 5)) rest = trim(rest + 5);

    // INT3 is INT 3.
    char three[] = "3";

    if(!strcmp(mnemonic, "INT") && !*rest) rest = three;

    while(*rest && count < 5)
    {
        int   depth = 0;
        char *q     = rest;

        while(*q && (depth || *q != ','))
        {
            if(*q == '[') depth++;
            if(*q == ']') depth--;

            q++;
        }

        char saved = *q;

        *q = '\0';

        char piece[96];

        snprintf(piece, sizeof(piece), "%s", rest);

        if(!parse_operand(piece, &operands[count]))
        {
            *error = "Invalid operand";
            return 0;
        }

        count++;
        rest = saved ? trim(q + 1) : q;
    }

    // EVEX's marks are the instruction's: the opmask and zeroing, rounding as an operand of its own, a broadcast.
    s.rounding = -1;

    for(int i = 0; i < count; i++)
    {
        if(operands[i].mask) s.mask = operands[i].mask;
        if(operands[i].zero) s.zero = true;
        if(operands[i].broadcast) s.broadcast = true;

        if(operands[i].kind == OPERAND_ROUNDING)
        {
            if(s.rounding >= 0) return 0;

            s.rounding = (int)operands[i].value;

            for(int j = i; j + 1 < count; j++) operands[j] = operands[j + 1];

            count--;
            i--;
        }
    }

    s.operands = operands;
    s.count    = count;

    // APX's instructions of REX2 alone: PUSHP and POPP (REX2.W with PUSH and POP), JMPABS (A1 and a 64-bit address).
    if(mode == 64 && count == 1 && (!strcmp(mnemonic, "PUSHP") || !strcmp(mnemonic, "POPP")))
    {
        const operand *o = &operands[0];

        if(o->kind != OPERAND_REGISTER || o->cls != CLASS_GPR || o->size != 8) return 0;

        out[0] = 0xD5;
        out[1] = (uint8_t)(0x08 | (o->number & 16 ? 0x10 : 0) | (o->number & 8 ? 1 : 0));
        out[2] = (uint8_t)((!strcmp(mnemonic, "PUSHP") ? 0x50 : 0x58) | (o->number & 7));
        *error = NULL;
        return 3;
    }

    if(mode == 64 && count == 1 && !strcmp(mnemonic, "JMPABS"))
    {
        if(operands[0].kind != OPERAND_IMMEDIATE) return 0;

        out[0] = 0xD5;
        out[1] = 0x00;
        out[2] = 0xA1;

        for(int i = 0; i < 8; i++) out[3 + i] = (uint8_t)((uint64_t)operands[0].value >> (8 * i));

        *error = NULL;
        return 11;
    }

    try_all(&s);

    if(!s.best_length) return 0;

    memcpy(out, s.best, s.best_length);
    *error = NULL;
    return s.best_length;
}