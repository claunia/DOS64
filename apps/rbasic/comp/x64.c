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
 * @file x64.c
 * @brief The x86-64 encoder of RBASIC's compiler.
 */

#include "comp/x64.h"

#include <stdlib.h>
#include <string.h>

void rbx_byte(rbx_code *c, uint8_t b)
{
    if(c->oom) return;
    if(c->len == c->cap)
    {
        size_t   cap = c->cap ? c->cap * 2 : 4096;
        uint8_t *p   = realloc(c->p, cap);
        if(!p)
        {
            c->oom = true;
            return;
        }
        c->p   = p;
        c->cap = cap;
    }
    c->p[c->len++] = b;
}

void rbx_u32(rbx_code *c, uint32_t v)
{
    for(int i = 0; i < 4; i++) rbx_byte(c, (uint8_t)(v >> (8 * i)));
}

void rbx_u64(rbx_code *c, uint64_t v)
{
    for(int i = 0; i < 8; i++) rbx_byte(c, (uint8_t)(v >> (8 * i)));
}

void rbx_patch(rbx_code *c, size_t at, size_t target)
{
    if(c->oom || at + 4 > c->len) return;
    uint32_t rel = (uint32_t)((int64_t)target - (int64_t)(at + 4));
    for(int i = 0; i < 4; i++) c->p[at + (size_t)i] = (uint8_t)(rel >> (8 * i));
}

/** The prefix, REX and opcode bytes of an instruction. */
static void head(rbx_code *c, uint8_t pfx, bool w, uint16_t op, int reg, int rm, bool force_rex)
{
    if(pfx) rbx_byte(c, pfx);
    uint8_t rex = (uint8_t)(0x40 | (w ? 8 : 0) | ((reg & 8) ? 4 : 0) | ((rm & 8) ? 1 : 0));
    if(rex != 0x40 || force_rex) rbx_byte(c, rex);
    if(op > 0xFF) rbx_byte(c, (uint8_t)(op >> 8));
    rbx_byte(c, (uint8_t)op);
}

/** The ModRM byte, the SIB and the displacement of [base + disp]. */
static void mem(rbx_code *c, int reg, int base, int32_t disp)
{
    int r = reg & 7, b = base & 7;
    if(disp == 0 && b != 5)
    {
        rbx_byte(c, (uint8_t)(r << 3 | b));
        if(b == 4) rbx_byte(c, 0x24);
    }
    else if(disp >= -128 && disp <= 127)
    {
        rbx_byte(c, (uint8_t)(0x40 | r << 3 | b));
        if(b == 4) rbx_byte(c, 0x24);
        rbx_byte(c, (uint8_t)disp);
    }
    else
    {
        rbx_byte(c, (uint8_t)(0x80 | r << 3 | b));
        if(b == 4) rbx_byte(c, 0x24);
        rbx_u32(c, (uint32_t)disp);
    }
}

void rbx_rm(rbx_code *c, uint8_t pfx, bool w, uint16_t op, int reg, int base, int32_t disp)
{
    head(c, pfx, w, op, reg, base, false);
    mem(c, reg, base, disp);
}

void rbx_rr(rbx_code *c, uint8_t pfx, bool w, uint16_t op, int reg, int rm)
{
    head(c, pfx, w, op, reg, rm, false);
    rbx_byte(c, (uint8_t)(0xC0 | (reg & 7) << 3 | (rm & 7)));
}

void rbx_load32(rbx_code *c, int reg, int base, int32_t disp) { rbx_rm(c, 0, false, 0x8B, reg, base, disp); }

void rbx_load64(rbx_code *c, int reg, int base, int32_t disp) { rbx_rm(c, 0, true, 0x8B, reg, base, disp); }

void rbx_loads16(rbx_code *c, int reg, int base, int32_t disp) { rbx_rm(c, 0, false, 0x0FBF, reg, base, disp); }

void rbx_loads32(rbx_code *c, int reg, int base, int32_t disp) { rbx_rm(c, 0, true, 0x63, reg, base, disp); }

void rbx_store16(rbx_code *c, int reg, int base, int32_t disp) { rbx_rm(c, 0x66, false, 0x89, reg, base, disp); }

void rbx_store32(rbx_code *c, int reg, int base, int32_t disp) { rbx_rm(c, 0, false, 0x89, reg, base, disp); }

void rbx_store64(rbx_code *c, int reg, int base, int32_t disp) { rbx_rm(c, 0, true, 0x89, reg, base, disp); }

void rbx_store_imm16(rbx_code *c, int base, int32_t disp, int16_t v)
{
    rbx_rm(c, 0x66, false, 0xC7, 0, base, disp);
    rbx_byte(c, (uint8_t)v);
    rbx_byte(c, (uint8_t)((uint16_t)v >> 8));
}

void rbx_store_imm32(rbx_code *c, int base, int32_t disp, int32_t v)
{
    rbx_rm(c, 0, false, 0xC7, 0, base, disp);
    rbx_u32(c, (uint32_t)v);
}

void rbx_mov_imm32(rbx_code *c, int reg, uint32_t v)
{
    if(reg & 8) rbx_byte(c, 0x41);
    rbx_byte(c, (uint8_t)(0xB8 + (reg & 7)));
    rbx_u32(c, v);
}

void rbx_mov_imm64(rbx_code *c, int reg, uint64_t v)
{
    rbx_byte(c, (uint8_t)(0x48 | ((reg & 8) ? 1 : 0)));
    rbx_byte(c, (uint8_t)(0xB8 + (reg & 7)));
    rbx_u64(c, v);
}

void rbx_mov64(rbx_code *c, int dst, int src) { rbx_rr(c, 0, true, 0x89, src, dst); }

void rbx_lea(rbx_code *c, int reg, int base, int32_t disp) { rbx_rm(c, 0, true, 0x8D, reg, base, disp); }

size_t rbx_lea_rip(rbx_code *c, int reg)
{
    rbx_byte(c, (uint8_t)(0x48 | ((reg & 8) ? 4 : 0)));
    rbx_byte(c, 0x8D);
    rbx_byte(c, (uint8_t)((reg & 7) << 3 | 5));
    size_t at = c->len;
    rbx_u32(c, 0);
    return at;
}

void rbx_alu(rbx_code *c, uint8_t op, bool w, int dst, int src) { rbx_rr(c, 0, w, op, src, dst); }

void rbx_imul(rbx_code *c, bool w, int dst, int src) { rbx_rr(c, 0, w, 0x0FAF, dst, src); }

void rbx_cmp_imm(rbx_code *c, bool w, int reg, int32_t v)
{
    if(v >= -128 && v <= 127)
    {
        rbx_rr(c, 0, w, 0x83, 7, reg);
        rbx_byte(c, (uint8_t)v);
    }
    else
    {
        rbx_rr(c, 0, w, 0x81, 7, reg);
        rbx_u32(c, (uint32_t)v);
    }
}

void rbx_add_imm(rbx_code *c, bool w, int reg, int32_t v)
{
    if(v >= -128 && v <= 127)
    {
        rbx_rr(c, 0, w, 0x83, 0, reg);
        rbx_byte(c, (uint8_t)v);
    }
    else
    {
        rbx_rr(c, 0, w, 0x81, 0, reg);
        rbx_u32(c, (uint32_t)v);
    }
}

void rbx_unary(rbx_code *c, bool w, int ext, int reg) { rbx_rr(c, 0, w, 0xF7, ext, reg); }

void rbx_movsx16(rbx_code *c, int dst, int src) { rbx_rr(c, 0, false, 0x0FBF, dst, src); }

void rbx_movsxd(rbx_code *c, int dst, int src) { rbx_rr(c, 0, true, 0x63, dst, src); }

void rbx_setcc(rbx_code *c, int cc, int reg8) { rbx_rr(c, 0, false, (uint16_t)(0x0F90 + cc), 0, reg8); }

void rbx_movzx8(rbx_code *c, int dst, int src8) { rbx_rr(c, 0, false, 0x0FB6, dst, src8); }

void rbx_bt(rbx_code *c, int ext, int reg, uint8_t bit)
{
    rbx_rr(c, 0, true, 0x0FBA, ext, reg);
    rbx_byte(c, bit);
}

void rbx_sse_rm(rbx_code *c, uint8_t pfx, uint8_t op, bool w, int xmm, int base, int32_t disp)
{ rbx_rm(c, pfx, w, (uint16_t)(0x0F00 | op), xmm, base, disp); }

void rbx_sse_rr(rbx_code *c, uint8_t pfx, uint8_t op, bool w, int xmm, int rm)
{ rbx_rr(c, pfx, w, (uint16_t)(0x0F00 | op), xmm, rm); }

size_t rbx_jmp(rbx_code *c)
{
    rbx_byte(c, 0xE9);
    size_t at = c->len;
    rbx_u32(c, 0);
    return at;
}

size_t rbx_jcc(rbx_code *c, int cc)
{
    rbx_byte(c, 0x0F);
    rbx_byte(c, (uint8_t)(0x80 + cc));
    size_t at = c->len;
    rbx_u32(c, 0);
    return at;
}

size_t rbx_call(rbx_code *c)
{
    rbx_byte(c, 0xE8);
    size_t at = c->len;
    rbx_u32(c, 0);
    return at;
}

void rbx_call_mem(rbx_code *c, int base, int32_t disp) { rbx_rm(c, 0, false, 0xFF, 2, base, disp); }

void rbx_jmp_reg(rbx_code *c, int reg) { rbx_rr(c, 0, false, 0xFF, 4, reg); }

void rbx_push(rbx_code *c, int reg)
{
    if(reg & 8) rbx_byte(c, 0x41);
    rbx_byte(c, (uint8_t)(0x50 + (reg & 7)));
}

void rbx_pop(rbx_code *c, int reg)
{
    if(reg & 8) rbx_byte(c, 0x41);
    rbx_byte(c, (uint8_t)(0x58 + (reg & 7)));
}