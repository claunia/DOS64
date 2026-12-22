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
 * @file cpu.c
 * @brief CALL ABSOLUTE's processor: an 8086 in real mode, with the 80186's additions, over the model's address space
 *        and ports (D327).
 *
 * It runs every instruction of the 8086 and those the 80186 added (PUSH of an immediate, IMUL by one, shifts by an
 * immediate count, PUSHA, POPA, ENTER, LEAVE, INS, OUTS), with their flags. What later processors added (the 0Fh
 * opcodes, the operand and address size prefixes, FS and GS) and the 8087's instructions stop the code with Advanced
 * feature unavailable, as an interrupt nothing serves does: QBasic itself needed no more than an 8086. A division
 * overflow is Division by zero, QBasic's answer to INT 0.
 *
 * An interrupt goes through its vector, so that a program may hook one; the vectors the model serves point into its
 * ROM, where reaching the vector runs the service in C (bios.c) and returns as IRET does, with the flags the service
 * set.
 */

#include "hw/internal.h"

#define F_CF    0x0001u
#define F_PF    0x0004u
#define F_AF    0x0010u
#define F_ZF    0x0040u
#define F_SF    0x0080u
#define F_TF    0x0100u
#define F_IF    0x0200u
#define F_DF    0x0400u
#define F_OF    0x0800u
#define F_ARITH (F_CF | F_PF | F_AF | F_ZF | F_SF | F_OF)

/** How often the processor asks whether Ctrl+Break was pressed, in instructions. */
#define BREAK_CHECK 65536u

typedef struct
{
    rbhw     *hw;
    rbhw_cpu *c;
    int       seg;  ///< A segment override, or -1.
    int       rep;  ///< 0, 0xF2 or 0xF3.
    int       err;  ///< An error that stops the code.
} cpu;

/** An operand that a ModR/M byte names: a register, or memory at seg:off. */
typedef struct
{
    int      mod, reg, rm;
    uint16_t seg, off;
} modrm;

static uint8_t rd8(cpu *p, uint16_t seg, uint16_t off) { return rbhw_read(p->hw, (uint32_t)seg * 16u + off); }

static void wr8(cpu *p, uint16_t seg, uint16_t off, uint8_t v) { rbhw_write(p->hw, (uint32_t)seg * 16u + off, v); }

static uint16_t rd16(cpu *p, uint16_t seg, uint16_t off)
{ return (uint16_t)(rd8(p, seg, off) | rd8(p, seg, (uint16_t)(off + 1)) << 8); }

static void wr16(cpu *p, uint16_t seg, uint16_t off, uint16_t v)
{
    wr8(p, seg, off, (uint8_t)v);
    wr8(p, seg, (uint16_t)(off + 1), (uint8_t)(v >> 8));
}

static uint8_t fetch8(cpu *p)
{
    uint8_t v = rd8(p, p->c->s[RBHW_CS], p->c->ip);
    p->c->ip++;
    return v;
}

static uint16_t fetch16(cpu *p)
{
    uint16_t v = rd16(p, p->c->s[RBHW_CS], p->c->ip);
    p->c->ip += 2;
    return v;
}

static void push(cpu *p, uint16_t v)
{
    p->c->r[RBHW_SP] -= 2;
    wr16(p, p->c->s[RBHW_SS], p->c->r[RBHW_SP], v);
}

static uint16_t pop(cpu *p)
{
    uint16_t v = rd16(p, p->c->s[RBHW_SS], p->c->r[RBHW_SP]);
    p->c->r[RBHW_SP] += 2;
    return v;
}

static uint8_t get_r8(const rbhw_cpu *c, int i) { return i < 4 ? (uint8_t)c->r[i] : (uint8_t)(c->r[i - 4] >> 8); }

static void set_r8(rbhw_cpu *c, int i, uint8_t v)
{
    if(i < 4)
        c->r[i] = (uint16_t)((c->r[i] & 0xFF00u) | v);
    else
        c->r[i - 4] = (uint16_t)((c->r[i - 4] & 0x00FFu) | (unsigned)v << 8);
}

static uint16_t default_seg(cpu *p, int s) { return p->c->s[p->seg >= 0 ? p->seg : s]; }

static void decode(cpu *p, modrm *m)
{
    uint8_t b = fetch8(p);
    m->mod    = b >> 6;
    m->reg    = (b >> 3) & 7;
    m->rm     = b & 7;
    if(m->mod == 3) return;
    const rbhw_cpu *c   = p->c;
    uint16_t        ea  = 0;
    int             seg = RBHW_DS;
    switch(m->rm)
    {
        case 0:
            ea = (uint16_t)(c->r[RBHW_BX] + c->r[RBHW_SI]);
            break;
        case 1:
            ea = (uint16_t)(c->r[RBHW_BX] + c->r[RBHW_DI]);
            break;
        case 2:
            ea  = (uint16_t)(c->r[RBHW_BP] + c->r[RBHW_SI]);
            seg = RBHW_SS;
            break;
        case 3:
            ea  = (uint16_t)(c->r[RBHW_BP] + c->r[RBHW_DI]);
            seg = RBHW_SS;
            break;
        case 4:
            ea = c->r[RBHW_SI];
            break;
        case 5:
            ea = c->r[RBHW_DI];
            break;
        case 6:
            if(m->mod == 0)
                ea = fetch16(p);
            else
            {
                ea  = c->r[RBHW_BP];
                seg = RBHW_SS;
            }
            break;
        default:
            ea = c->r[RBHW_BX];
            break;
    }
    if(m->mod == 1)
        ea = (uint16_t)(ea + (int8_t)fetch8(p));
    else if(m->mod == 2)
        ea = (uint16_t)(ea + fetch16(p));
    m->seg = default_seg(p, seg);
    m->off = ea;
}

static uint8_t get_e8(cpu *p, const modrm *m) { return m->mod == 3 ? get_r8(p->c, m->rm) : rd8(p, m->seg, m->off); }

static uint16_t get_e16(cpu *p, const modrm *m) { return m->mod == 3 ? p->c->r[m->rm] : rd16(p, m->seg, m->off); }

static void set_e8(cpu *p, const modrm *m, uint8_t v)
{
    if(m->mod == 3)
        set_r8(p->c, m->rm, v);
    else
        wr8(p, m->seg, m->off, v);
}

static void set_e16(cpu *p, const modrm *m, uint16_t v)
{
    if(m->mod == 3)
        p->c->r[m->rm] = v;
    else
        wr16(p, m->seg, m->off, v);
}

/* Flags */

static void set_flag(rbhw_cpu *c, uint16_t f, bool on)
{ c->flags = on ? (uint16_t)(c->flags | f) : (uint16_t)(c->flags & ~f); }

static bool flag(const rbhw_cpu *c, uint16_t f) { return (c->flags & f) != 0; }

static void szp(rbhw_cpu *c, uint32_t r, int w)
{
    uint32_t mask = w == 8 ? 0xFFu : 0xFFFFu;
    r &= mask;
    set_flag(c, F_ZF, r == 0);
    set_flag(c, F_SF, (r >> (w - 1)) & 1);
    unsigned b = r & 0xFF;
    b ^= b >> 4;
    b ^= b >> 2;
    b ^= b >> 1;
    set_flag(c, F_PF, !(b & 1));
}

/** The eight operations of 00h to 3Fh and of 80h to 83h: ADD, OR, ADC, SBB, AND, SUB, XOR, CMP. */
static uint32_t alu(rbhw_cpu *c, int op, uint32_t a, uint32_t b, int w)
{
    uint32_t mask = w == 8 ? 0xFFu : 0xFFFFu, sign = 1u << (w - 1), r;
    switch(op)
    {
        case 0:
        case 2:
        {
            uint32_t carry = op == 2 && flag(c, F_CF) ? 1 : 0;
            r              = a + b + carry;
            set_flag(c, F_CF, r > mask);
            set_flag(c, F_OF, ((a ^ r) & (b ^ r) & sign) != 0);
            set_flag(c, F_AF, ((a ^ b ^ r) & 0x10) != 0);
            break;
        }
        case 3:
        case 5:
        case 7:
        {
            uint32_t borrow = op == 3 && flag(c, F_CF) ? 1 : 0;
            r               = a - b - borrow;
            set_flag(c, F_CF, a < b + borrow);
            set_flag(c, F_OF, ((a ^ b) & (a ^ r) & sign) != 0);
            set_flag(c, F_AF, ((a ^ b ^ r) & 0x10) != 0);
            break;
        }
        default:
            r = op == 1 ? (a | b) : op == 4 ? (a & b) : (a ^ b);
            set_flag(c, F_CF, false);
            set_flag(c, F_OF, false);
            set_flag(c, F_AF, false);
            break;
    }
    r &= mask;
    szp(c, r, w);
    return r;
}

static uint32_t inc_dec(rbhw_cpu *c, uint32_t a, bool dec, int w)
{
    bool     cf = flag(c, F_CF);
    uint32_t r  = alu(c, dec ? 5 : 0, a, 1, w);
    set_flag(c, F_CF, cf);
    return r;
}

/** The shifts and rotations of D0h to D3h and C0h, C1h: ROL, ROR, RCL, RCR, SHL, SHR, SAL, SAR. */
static uint32_t shift(rbhw_cpu *c, int op, uint32_t a, unsigned count, int w)
{
    uint32_t mask = w == 8 ? 0xFFu : 0xFFFFu, sign = 1u << (w - 1);
    count &= 31;
    if(count == 0) return a;
    uint32_t r = a & mask;
    for(unsigned i = 0; i < count; i++)
    {
        bool cf;
        switch(op)
        {
            case 0:
                cf = (r & sign) != 0;
                r  = ((r << 1) | (cf ? 1 : 0)) & mask;
                break;
            case 1:
                cf = r & 1;
                r  = (r >> 1) | (cf ? sign : 0);
                break;
            case 2:
                cf = (r & sign) != 0;
                r  = ((r << 1) | (flag(c, F_CF) ? 1 : 0)) & mask;
                break;
            case 3:
                cf = r & 1;
                r  = (r >> 1) | (flag(c, F_CF) ? sign : 0);
                break;
            case 4:
            case 6:
                cf = (r & sign) != 0;
                r  = (r << 1) & mask;
                break;
            case 5:
                cf = r & 1;
                r >>= 1;
                break;
            default:
                cf = r & 1;
                r  = (r >> 1) | (r & sign);
                break;
        }
        set_flag(c, F_CF, cf);
    }
    switch(op)
    {
        case 0:
        case 2:
            set_flag(c, F_OF, (((r & sign) != 0) ^ flag(c, F_CF)));
            break;
        case 1:
        case 3:
            set_flag(c, F_OF, ((r ^ (r << 1)) & sign) != 0);
            break;
        case 4:
        case 6:
            set_flag(c, F_OF, (((r & sign) != 0) ^ flag(c, F_CF)));
            szp(c, r, w);
            break;
        case 5:
            set_flag(c, F_OF, count == 1 && (a & sign));
            szp(c, r, w);
            break;
        default:
            set_flag(c, F_OF, false);
            szp(c, r, w);
            break;
    }
    return r;
}

static bool condition(const rbhw_cpu *c, int cc)
{
    bool r;
    switch(cc >> 1)
    {
        case 0:
            r = flag(c, F_OF);
            break;
        case 1:
            r = flag(c, F_CF);
            break;
        case 2:
            r = flag(c, F_ZF);
            break;
        case 3:
            r = flag(c, F_CF) || flag(c, F_ZF);
            break;
        case 4:
            r = flag(c, F_SF);
            break;
        case 5:
            r = flag(c, F_PF);
            break;
        case 6:
            r = flag(c, F_SF) != flag(c, F_OF);
            break;
        default:
            r = flag(c, F_ZF) || flag(c, F_SF) != flag(c, F_OF);
            break;
    }
    return (cc & 1) ? !r : r;
}

static void interrupt(cpu *p, int n)
{
    rbhw_cpu *c  = p->c;
    uint16_t  ip = rd16(p, 0, (uint16_t)(n * 4)), cs = rd16(p, 0, (uint16_t)(n * 4 + 2));
    if(ip == 0 && cs == 0)
    {
        p->err = RB_ERR_ADVANCED_FEATURE; /* Nothing serves it. */
        return;
    }
    push(p, c->flags);
    push(p, c->s[RBHW_CS]);
    push(p, c->ip);
    set_flag(c, F_IF | F_TF, false);
    c->s[RBHW_CS] = cs;
    c->ip         = ip;
}

/* Group 3: TEST, NOT, NEG, MUL, IMUL, DIV, IDIV. */
static void group3(cpu *p, const modrm *m, int w)
{
    rbhw_cpu *c = p->c;
    uint32_t  a = w == 8 ? get_e8(p, m) : get_e16(p, m);
    switch(m->reg)
    {
        case 0:
        case 1:
            alu(c, 4, a, w == 8 ? fetch8(p) : fetch16(p), w);
            return;
        case 2:
            if(w == 8)
                set_e8(p, m, (uint8_t)~a);
            else
                set_e16(p, m, (uint16_t)~a);
            return;
        case 3:
        {
            uint32_t r = alu(c, 5, 0, a, w);
            set_flag(c, F_CF, a != 0);
            if(w == 8)
                set_e8(p, m, (uint8_t)r);
            else
                set_e16(p, m, (uint16_t)r);
            return;
        }
        case 4:
        case 5:
        {
            bool over;
            if(w == 8)
            {
                if(m->reg == 4)
                {
                    uint16_t r    = (uint16_t)(get_r8(c, 0) * a);
                    c->r[RBHW_AX] = r;
                    over          = (r >> 8) != 0;
                }
                else
                {
                    int16_t r     = (int16_t)((int8_t)get_r8(c, 0) * (int8_t)a);
                    c->r[RBHW_AX] = (uint16_t)r;
                    over          = r != (int8_t)r;
                }
            }
            else
            {
                if(m->reg == 4)
                {
                    uint32_t r    = (uint32_t)c->r[RBHW_AX] * a;
                    c->r[RBHW_AX] = (uint16_t)r;
                    c->r[RBHW_DX] = (uint16_t)(r >> 16);
                    over          = (r >> 16) != 0;
                }
                else
                {
                    int32_t r     = (int32_t)(int16_t)c->r[RBHW_AX] * (int16_t)a;
                    c->r[RBHW_AX] = (uint16_t)r;
                    c->r[RBHW_DX] = (uint16_t)((uint32_t)r >> 16);
                    over          = r != (int16_t)r;
                }
            }
            set_flag(c, F_CF, over);
            set_flag(c, F_OF, over);
            return;
        }
        case 6:
        {
            if(a == 0)
            {
                p->err = RB_ERR_DIVISION_BY_ZERO;
                return;
            }
            if(w == 8)
            {
                uint32_t n = c->r[RBHW_AX], q = n / a;
                if(q > 0xFF)
                {
                    p->err = RB_ERR_DIVISION_BY_ZERO;
                    return;
                }
                c->r[RBHW_AX] = (uint16_t)((n % a) << 8 | q);
            }
            else
            {
                uint32_t n = (uint32_t)c->r[RBHW_DX] << 16 | c->r[RBHW_AX], q = n / a;
                if(q > 0xFFFF)
                {
                    p->err = RB_ERR_DIVISION_BY_ZERO;
                    return;
                }
                c->r[RBHW_AX] = (uint16_t)q;
                c->r[RBHW_DX] = (uint16_t)(n % a);
            }
            return;
        }
        default:
        {
            if(a == 0)
            {
                p->err = RB_ERR_DIVISION_BY_ZERO;
                return;
            }
            if(w == 8)
            {
                int32_t n = (int16_t)c->r[RBHW_AX], d = (int8_t)a, q = n / d;
                if(q > 127 || q < -128)
                {
                    p->err = RB_ERR_DIVISION_BY_ZERO;
                    return;
                }
                c->r[RBHW_AX] = (uint16_t)((uint8_t)(n % d) << 8 | (uint8_t)q);
            }
            else
            {
                int64_t n = (int32_t)((uint32_t)c->r[RBHW_DX] << 16 | c->r[RBHW_AX]), d = (int16_t)a, q = n / d;
                if(q > 32767 || q < -32768)
                {
                    p->err = RB_ERR_DIVISION_BY_ZERO;
                    return;
                }
                c->r[RBHW_AX] = (uint16_t)q;
                c->r[RBHW_DX] = (uint16_t)(n % d);
            }
            return;
        }
    }
}

/** One string instruction's step: MOVS, CMPS, STOS, LODS, SCAS, INS, OUTS. */
static void string_step(cpu *p, uint8_t op)
{
    rbhw_cpu *c    = p->c;
    int       w    = (op & 1) ? 16 : 8;
    int       step = (flag(c, F_DF) ? -1 : 1) * (w / 8);
    uint16_t  src = default_seg(p, RBHW_DS), es = c->s[RBHW_ES];
    switch(op & 0xFE)
    {
        case 0xA4:
            if(w == 8)
                wr8(p, es, c->r[RBHW_DI], rd8(p, src, c->r[RBHW_SI]));
            else
                wr16(p, es, c->r[RBHW_DI], rd16(p, src, c->r[RBHW_SI]));
            c->r[RBHW_SI] = (uint16_t)(c->r[RBHW_SI] + step);
            c->r[RBHW_DI] = (uint16_t)(c->r[RBHW_DI] + step);
            break;
        case 0xA6:
        {
            uint32_t a = w == 8 ? rd8(p, src, c->r[RBHW_SI]) : rd16(p, src, c->r[RBHW_SI]);
            uint32_t b = w == 8 ? rd8(p, es, c->r[RBHW_DI]) : rd16(p, es, c->r[RBHW_DI]);
            alu(c, 7, a, b, w);
            c->r[RBHW_SI] = (uint16_t)(c->r[RBHW_SI] + step);
            c->r[RBHW_DI] = (uint16_t)(c->r[RBHW_DI] + step);
            break;
        }
        case 0xAA:
            if(w == 8)
                wr8(p, es, c->r[RBHW_DI], (uint8_t)c->r[RBHW_AX]);
            else
                wr16(p, es, c->r[RBHW_DI], c->r[RBHW_AX]);
            c->r[RBHW_DI] = (uint16_t)(c->r[RBHW_DI] + step);
            break;
        case 0xAC:
            if(w == 8)
                set_r8(c, 0, rd8(p, src, c->r[RBHW_SI]));
            else
                c->r[RBHW_AX] = rd16(p, src, c->r[RBHW_SI]);
            c->r[RBHW_SI] = (uint16_t)(c->r[RBHW_SI] + step);
            break;
        case 0xAE:
        {
            uint32_t b = w == 8 ? rd8(p, es, c->r[RBHW_DI]) : rd16(p, es, c->r[RBHW_DI]);
            alu(c, 7, w == 8 ? (uint32_t)(c->r[RBHW_AX] & 0xFF) : c->r[RBHW_AX], b, w);
            c->r[RBHW_DI] = (uint16_t)(c->r[RBHW_DI] + step);
            break;
        }
        case 0x6C:
        {
            uint8_t lo = rbhw_port_read(p->hw, c->r[RBHW_DX]);
            if(w == 8)
                wr8(p, es, c->r[RBHW_DI], lo);
            else
                wr16(p, es, c->r[RBHW_DI], (uint16_t)(lo | rbhw_port_read(p->hw, (uint16_t)(c->r[RBHW_DX] + 1)) << 8));
            c->r[RBHW_DI] = (uint16_t)(c->r[RBHW_DI] + step);
            break;
        }
        default:
        {
            uint16_t v = w == 8 ? rd8(p, src, c->r[RBHW_SI]) : rd16(p, src, c->r[RBHW_SI]);
            rbhw_port_write(p->hw, c->r[RBHW_DX], (uint8_t)v);
            if(w == 16) rbhw_port_write(p->hw, (uint16_t)(c->r[RBHW_DX] + 1), (uint8_t)(v >> 8));
            c->r[RBHW_SI] = (uint16_t)(c->r[RBHW_SI] + step);
            break;
        }
    }
}

static void string_op(cpu *p, uint8_t op)
{
    rbhw_cpu *c = p->c;
    if(p->rep == 0)
    {
        string_step(p, op);
        return;
    }
    bool compares = (op & 0xFE) == 0xA6 || (op & 0xFE) == 0xAE;
    while(c->r[RBHW_CX] != 0)
    {
        string_step(p, op);
        c->r[RBHW_CX]--;
        if(compares && flag(c, F_ZF) != (p->rep == 0xF3)) break;
    }
}

/** Returns from an interrupt the model served: IRET, with the arithmetic flags the service left. */
static void serve(cpu *p, int n)
{
    rbhw_cpu *c   = p->c;
    int       err = rbhw_bios_interrupt(p->hw, n);
    if(err)
    {
        p->err = err;
        return;
    }
    c->ip          = pop(p);
    c->s[RBHW_CS]  = pop(p);
    uint16_t flags = pop(p);
    c->flags       = (uint16_t)((flags & ~F_ARITH) | (c->flags & F_ARITH) | 0x0002u);
}

static void step(cpu *p)
{
    rbhw_cpu *c = p->c;
    p->seg      = -1;
    p->rep      = 0;
    uint8_t op;
    for(;;)
    {
        op = fetch8(p);
        if(op == 0x26 || op == 0x2E || op == 0x36 || op == 0x3E)
            p->seg = (op >> 3) & 3;
        else if(op == 0xF2 || op == 0xF3)
            p->rep = op;
        else if(op != 0xF0)
            break;
    }
    modrm m;
    if(op < 0x40 && (op & 7) < 6)
    {
        int aop = op >> 3;
        switch(op & 7)
        {
            case 0:
                decode(p, &m);
                {
                    uint32_t r = alu(c, aop, get_e8(p, &m), get_r8(c, m.reg), 8);
                    if(aop != 7) set_e8(p, &m, (uint8_t)r);
                }
                return;
            case 1:
                decode(p, &m);
                {
                    uint32_t r = alu(c, aop, get_e16(p, &m), c->r[m.reg], 16);
                    if(aop != 7) set_e16(p, &m, (uint16_t)r);
                }
                return;
            case 2:
                decode(p, &m);
                {
                    uint32_t r = alu(c, aop, get_r8(c, m.reg), get_e8(p, &m), 8);
                    if(aop != 7) set_r8(c, m.reg, (uint8_t)r);
                }
                return;
            case 3:
                decode(p, &m);
                {
                    uint32_t r = alu(c, aop, c->r[m.reg], get_e16(p, &m), 16);
                    if(aop != 7) c->r[m.reg] = (uint16_t)r;
                }
                return;
            case 4:
            {
                uint32_t r = alu(c, aop, c->r[RBHW_AX] & 0xFF, fetch8(p), 8);
                if(aop != 7) set_r8(c, 0, (uint8_t)r);
                return;
            }
            default:
            {
                uint32_t r = alu(c, aop, c->r[RBHW_AX], fetch16(p), 16);
                if(aop != 7) c->r[RBHW_AX] = (uint16_t)r;
                return;
            }
        }
    }
    if(op >= 0x40 && op <= 0x4F)
    {
        c->r[op & 7] = (uint16_t)inc_dec(c, c->r[op & 7], op >= 0x48, 16);
        return;
    }
    if(op >= 0x50 && op <= 0x57)
    {
        push(p, c->r[op & 7]);
        return;
    }
    if(op >= 0x58 && op <= 0x5F)
    {
        c->r[op & 7] = pop(p);
        return;
    }
    if(op >= 0x70 && op <= 0x7F)
    {
        int8_t d = (int8_t)fetch8(p);
        if(condition(c, op & 15)) c->ip = (uint16_t)(c->ip + d);
        return;
    }
    if(op >= 0x91 && op <= 0x97)
    {
        uint16_t t    = c->r[op & 7];
        c->r[op & 7]  = c->r[RBHW_AX];
        c->r[RBHW_AX] = t;
        return;
    }
    if(op >= 0xB0 && op <= 0xB7)
    {
        set_r8(c, op & 7, fetch8(p));
        return;
    }
    if(op >= 0xB8 && op <= 0xBF)
    {
        c->r[op & 7] = fetch16(p);
        return;
    }
    if(op >= 0xD8 && op <= 0xDF)
    {
        p->err = RB_ERR_ADVANCED_FEATURE; /* The 8087's. */
        return;
    }
    switch(op)
    {
        case 0x06:
        case 0x0E:
        case 0x16:
        case 0x1E:
            push(p, c->s[op >> 3]);
            return;
        case 0x07:
        case 0x17:
        case 0x1F:
            c->s[op >> 3] = pop(p);
            return;
        case 0x27:
        case 0x2F:
        {
            uint8_t al = (uint8_t)c->r[RBHW_AX], old = al;
            bool    cf = flag(c, F_CF);
            if((al & 0x0F) > 9 || flag(c, F_AF))
            {
                al = op == 0x27 ? (uint8_t)(al + 6) : (uint8_t)(al - 6);
                set_flag(c, F_AF, true);
            }
            else
                set_flag(c, F_AF, false);
            if(old > 0x99 || cf)
            {
                al = op == 0x27 ? (uint8_t)(al + 0x60) : (uint8_t)(al - 0x60);
                set_flag(c, F_CF, true);
            }
            else
                set_flag(c, F_CF, false);
            set_r8(c, 0, al);
            szp(c, al, 8);
            return;
        }
        case 0x37:
        case 0x3F:
        {
            bool adjust = (c->r[RBHW_AX] & 0x0F) > 9 || flag(c, F_AF);
            if(adjust)
            {
                if(op == 0x37)
                    c->r[RBHW_AX] = (uint16_t)(c->r[RBHW_AX] + 0x106);
                else
                    c->r[RBHW_AX] = (uint16_t)(c->r[RBHW_AX] - 0x106);
            }
            set_flag(c, F_AF | F_CF, adjust);
            c->r[RBHW_AX] &= 0xFF0Fu;
            return;
        }
        case 0x60:
        {
            uint16_t sp = c->r[RBHW_SP];
            for(int i = 0; i < 8; i++) push(p, i == RBHW_SP ? sp : c->r[i]);
            return;
        }
        case 0x61:
            for(int i = 7; i >= 0; i--)
            {
                uint16_t v = pop(p);
                if(i != RBHW_SP) c->r[i] = v;
            }
            return;
        case 0x68:
            push(p, fetch16(p));
            return;
        case 0x6A:
            push(p, (uint16_t)(int8_t)fetch8(p));
            return;
        case 0x69:
        case 0x6B:
        {
            decode(p, &m);
            int32_t a   = (int16_t)get_e16(p, &m);
            int32_t b   = op == 0x69 ? (int16_t)fetch16(p) : (int8_t)fetch8(p);
            int32_t r   = a * b;
            c->r[m.reg] = (uint16_t)r;
            set_flag(c, F_CF | F_OF, r != (int16_t)r);
            return;
        }
        case 0x6C:
        case 0x6D:
        case 0x6E:
        case 0x6F:
        case 0xA4:
        case 0xA5:
        case 0xA6:
        case 0xA7:
        case 0xAA:
        case 0xAB:
        case 0xAC:
        case 0xAD:
        case 0xAE:
        case 0xAF:
            string_op(p, op);
            return;
        case 0x80:
        case 0x82:
            decode(p, &m);
            {
                uint32_t r = alu(c, m.reg, get_e8(p, &m), fetch8(p), 8);
                if(m.reg != 7) set_e8(p, &m, (uint8_t)r);
            }
            return;
        case 0x81:
        case 0x83:
            decode(p, &m);
            {
                uint32_t b = op == 0x81 ? fetch16(p) : (uint16_t)(int8_t)fetch8(p);
                uint32_t r = alu(c, m.reg, get_e16(p, &m), b, 16);
                if(m.reg != 7) set_e16(p, &m, (uint16_t)r);
            }
            return;
        case 0x84:
            decode(p, &m);
            alu(c, 4, get_e8(p, &m), get_r8(c, m.reg), 8);
            return;
        case 0x85:
            decode(p, &m);
            alu(c, 4, get_e16(p, &m), c->r[m.reg], 16);
            return;
        case 0x86:
        {
            decode(p, &m);
            uint8_t t = get_e8(p, &m);
            set_e8(p, &m, get_r8(c, m.reg));
            set_r8(c, m.reg, t);
            return;
        }
        case 0x87:
        {
            decode(p, &m);
            uint16_t t = get_e16(p, &m);
            set_e16(p, &m, c->r[m.reg]);
            c->r[m.reg] = t;
            return;
        }
        case 0x88:
            decode(p, &m);
            set_e8(p, &m, get_r8(c, m.reg));
            return;
        case 0x89:
            decode(p, &m);
            set_e16(p, &m, c->r[m.reg]);
            return;
        case 0x8A:
            decode(p, &m);
            set_r8(c, m.reg, get_e8(p, &m));
            return;
        case 0x8B:
            decode(p, &m);
            c->r[m.reg] = get_e16(p, &m);
            return;
        case 0x8C:
            decode(p, &m);
            set_e16(p, &m, c->s[m.reg & 3]);
            return;
        case 0x8D:
            decode(p, &m);
            c->r[m.reg] = m.off;
            return;
        case 0x8E:
            decode(p, &m);
            c->s[m.reg & 3] = get_e16(p, &m);
            return;
        case 0x8F:
            decode(p, &m);
            set_e16(p, &m, pop(p));
            return;
        case 0x90:
        case 0x9B:
            return;
        case 0x98:
            c->r[RBHW_AX] = (uint16_t)(int8_t)c->r[RBHW_AX];
            return;
        case 0x99:
            c->r[RBHW_DX] = (c->r[RBHW_AX] & 0x8000u) ? 0xFFFF : 0;
            return;
        case 0x9A:
        {
            uint16_t ip = fetch16(p), cs = fetch16(p);
            push(p, c->s[RBHW_CS]);
            push(p, c->ip);
            c->s[RBHW_CS] = cs;
            c->ip         = ip;
            return;
        }
        case 0x9C:
            push(p, c->flags);
            return;
        case 0x9D:
            c->flags = (uint16_t)((pop(p) & 0x0FD5u) | 0x0002u);
            return;
        case 0x9E:
            c->flags = (uint16_t)((c->flags & 0xFF00u) | ((c->r[RBHW_AX] >> 8) & 0xD5u) | 0x02u);
            return;
        case 0x9F:
            set_r8(c, 4, (uint8_t)c->flags);
            return;
        case 0xA0:
            set_r8(c, 0, rd8(p, default_seg(p, RBHW_DS), fetch16(p)));
            return;
        case 0xA1:
            c->r[RBHW_AX] = rd16(p, default_seg(p, RBHW_DS), fetch16(p));
            return;
        case 0xA2:
            wr8(p, default_seg(p, RBHW_DS), fetch16(p), (uint8_t)c->r[RBHW_AX]);
            return;
        case 0xA3:
            wr16(p, default_seg(p, RBHW_DS), fetch16(p), c->r[RBHW_AX]);
            return;
        case 0xA8:
            alu(c, 4, c->r[RBHW_AX] & 0xFF, fetch8(p), 8);
            return;
        case 0xA9:
            alu(c, 4, c->r[RBHW_AX], fetch16(p), 16);
            return;
        case 0xC0:
        case 0xC1:
        case 0xD0:
        case 0xD1:
        case 0xD2:
        case 0xD3:
        {
            decode(p, &m);
            int      w     = (op & 1) ? 16 : 8;
            unsigned count = op <= 0xC1 ? fetch8(p) : op <= 0xD1 ? 1 : (c->r[RBHW_CX] & 0xFF);
            if(w == 8)
                set_e8(p, &m, (uint8_t)shift(c, m.reg, get_e8(p, &m), count, 8));
            else
                set_e16(p, &m, (uint16_t)shift(c, m.reg, get_e16(p, &m), count, 16));
            return;
        }
        case 0xC2:
        {
            uint16_t n = fetch16(p);
            c->ip      = pop(p);
            c->r[RBHW_SP] += n;
            return;
        }
        case 0xC3:
            c->ip = pop(p);
            return;
        case 0xC4:
        case 0xC5:
            decode(p, &m);
            c->r[m.reg]                          = rd16(p, m.seg, m.off);
            c->s[op == 0xC4 ? RBHW_ES : RBHW_DS] = rd16(p, m.seg, (uint16_t)(m.off + 2));
            return;
        case 0xC6:
            decode(p, &m);
            set_e8(p, &m, fetch8(p));
            return;
        case 0xC7:
            decode(p, &m);
            set_e16(p, &m, fetch16(p));
            return;
        case 0xC8:
        {
            uint16_t size  = fetch16(p);
            uint8_t  level = fetch8(p) & 31;
            push(p, c->r[RBHW_BP]);
            uint16_t frame = c->r[RBHW_SP];
            for(int i = 1; i < level; i++)
            {
                c->r[RBHW_BP] -= 2;
                push(p, rd16(p, c->s[RBHW_SS], c->r[RBHW_BP]));
            }
            if(level > 0) push(p, frame);
            c->r[RBHW_BP] = frame;
            c->r[RBHW_SP] -= size;
            return;
        }
        case 0xC9:
            c->r[RBHW_SP] = c->r[RBHW_BP];
            c->r[RBHW_BP] = pop(p);
            return;
        case 0xCA:
        case 0xCB:
        {
            uint16_t n    = op == 0xCA ? fetch16(p) : 0;
            c->ip         = pop(p);
            c->s[RBHW_CS] = pop(p);
            c->r[RBHW_SP] += n;
            return;
        }
        case 0xCC:
            interrupt(p, 3);
            return;
        case 0xCD:
            interrupt(p, fetch8(p));
            return;
        case 0xCE:
            if(flag(c, F_OF)) interrupt(p, 4);
            return;
        case 0xCF:
            c->ip         = pop(p);
            c->s[RBHW_CS] = pop(p);
            c->flags      = (uint16_t)((pop(p) & 0x0FD5u) | 0x0002u);
            return;
        case 0xD4:
        {
            uint8_t base = fetch8(p), al = (uint8_t)c->r[RBHW_AX];
            if(base == 0)
            {
                p->err = RB_ERR_DIVISION_BY_ZERO;
                return;
            }
            c->r[RBHW_AX] = (uint16_t)((al / base) << 8 | (al % base));
            szp(c, c->r[RBHW_AX] & 0xFF, 8);
            return;
        }
        case 0xD5:
        {
            uint8_t base  = fetch8(p);
            uint8_t al    = (uint8_t)((c->r[RBHW_AX] & 0xFF) + (c->r[RBHW_AX] >> 8) * base);
            c->r[RBHW_AX] = al;
            szp(c, al, 8);
            return;
        }
        case 0xD6:
            set_r8(c, 0, flag(c, F_CF) ? 0xFF : 0x00);
            return;
        case 0xD7:
            set_r8(c, 0, rd8(p, default_seg(p, RBHW_DS), (uint16_t)(c->r[RBHW_BX] + (c->r[RBHW_AX] & 0xFF))));
            return;
        case 0xE0:
        case 0xE1:
        case 0xE2:
        {
            int8_t d = (int8_t)fetch8(p);
            c->r[RBHW_CX]--;
            bool go = c->r[RBHW_CX] != 0;
            if(op == 0xE0) go = go && !flag(c, F_ZF);
            if(op == 0xE1) go = go && flag(c, F_ZF);
            if(go) c->ip = (uint16_t)(c->ip + d);
            return;
        }
        case 0xE3:
        {
            int8_t d = (int8_t)fetch8(p);
            if(c->r[RBHW_CX] == 0) c->ip = (uint16_t)(c->ip + d);
            return;
        }
        case 0xE4:
            set_r8(c, 0, rbhw_port_read(p->hw, fetch8(p)));
            return;
        case 0xE5:
        {
            uint8_t port  = fetch8(p);
            uint8_t lo    = rbhw_port_read(p->hw, port);
            c->r[RBHW_AX] = (uint16_t)(lo | rbhw_port_read(p->hw, (uint16_t)(port + 1)) << 8);
            return;
        }
        case 0xE6:
            rbhw_port_write(p->hw, fetch8(p), (uint8_t)c->r[RBHW_AX]);
            return;
        case 0xE7:
        {
            uint8_t port = fetch8(p);
            rbhw_port_write(p->hw, port, (uint8_t)c->r[RBHW_AX]);
            rbhw_port_write(p->hw, (uint16_t)(port + 1), (uint8_t)(c->r[RBHW_AX] >> 8));
            return;
        }
        case 0xE8:
        {
            uint16_t d = fetch16(p);
            push(p, c->ip);
            c->ip = (uint16_t)(c->ip + d);
            return;
        }
        case 0xE9:
        {
            uint16_t d = fetch16(p);
            c->ip      = (uint16_t)(c->ip + d);
            return;
        }
        case 0xEA:
        {
            uint16_t ip = fetch16(p), cs = fetch16(p);
            c->s[RBHW_CS] = cs;
            c->ip         = ip;
            return;
        }
        case 0xEB:
        {
            int8_t d = (int8_t)fetch8(p);
            c->ip    = (uint16_t)(c->ip + d);
            return;
        }
        case 0xEC:
            set_r8(c, 0, rbhw_port_read(p->hw, c->r[RBHW_DX]));
            return;
        case 0xED:
        {
            uint8_t lo    = rbhw_port_read(p->hw, c->r[RBHW_DX]);
            c->r[RBHW_AX] = (uint16_t)(lo | rbhw_port_read(p->hw, (uint16_t)(c->r[RBHW_DX] + 1)) << 8);
            return;
        }
        case 0xEE:
            rbhw_port_write(p->hw, c->r[RBHW_DX], (uint8_t)c->r[RBHW_AX]);
            return;
        case 0xEF:
            rbhw_port_write(p->hw, c->r[RBHW_DX], (uint8_t)c->r[RBHW_AX]);
            rbhw_port_write(p->hw, (uint16_t)(c->r[RBHW_DX] + 1), (uint8_t)(c->r[RBHW_AX] >> 8));
            return;
        case 0xF5:
            set_flag(c, F_CF, !flag(c, F_CF));
            return;
        case 0xF6:
            decode(p, &m);
            group3(p, &m, 8);
            return;
        case 0xF7:
            decode(p, &m);
            group3(p, &m, 16);
            return;
        case 0xF8:
        case 0xF9:
            set_flag(c, F_CF, op & 1);
            return;
        case 0xFA:
        case 0xFB:
            set_flag(c, F_IF, op & 1);
            return;
        case 0xFC:
        case 0xFD:
            set_flag(c, F_DF, op & 1);
            return;
        case 0xFE:
            decode(p, &m);
            if(m.reg > 1)
            {
                p->err = RB_ERR_ADVANCED_FEATURE;
                return;
            }
            set_e8(p, &m, (uint8_t)inc_dec(c, get_e8(p, &m), m.reg == 1, 8));
            return;
        case 0xFF:
            decode(p, &m);
            switch(m.reg)
            {
                case 0:
                case 1:
                    set_e16(p, &m, (uint16_t)inc_dec(c, get_e16(p, &m), m.reg == 1, 16));
                    return;
                case 2:
                {
                    uint16_t target = get_e16(p, &m);
                    push(p, c->ip);
                    c->ip = target;
                    return;
                }
                case 3:
                {
                    uint16_t ip = rd16(p, m.seg, m.off), cs = rd16(p, m.seg, (uint16_t)(m.off + 2));
                    push(p, c->s[RBHW_CS]);
                    push(p, c->ip);
                    c->s[RBHW_CS] = cs;
                    c->ip         = ip;
                    return;
                }
                case 4:
                    c->ip = get_e16(p, &m);
                    return;
                case 5:
                    c->ip         = rd16(p, m.seg, m.off);
                    c->s[RBHW_CS] = rd16(p, m.seg, (uint16_t)(m.off + 2));
                    return;
                case 6:
                    push(p, get_e16(p, &m));
                    return;
                default:
                    p->err = RB_ERR_ADVANCED_FEATURE;
                    return;
            }
        default:
            /* HLT, the 80286's and later processors' opcodes and prefixes, and those no processor has. */
            p->err = RB_ERR_ADVANCED_FEATURE;
            return;
    }
}

int rbhw_cpu_run(rbhw *hw, uint16_t stop_cs, uint16_t stop_ip)
{
    cpu       p = {hw, &hw->cpu, -1, 0, RB_OK};
    rbhw_cpu *c = &hw->cpu;
    for(uint32_t n = 1;; n++)
    {
        if(c->s[RBHW_CS] == stop_cs && c->ip == stop_ip) return RB_OK;
        if(c->s[RBHW_CS] == 0xF000 && c->ip >= RBHW_ROM_STUBS && rbhw_bios_serves(c->ip - RBHW_ROM_STUBS))
            serve(&p, c->ip - RBHW_ROM_STUBS);
        else
            step(&p);
        if(p.err) return p.err;
        if(n % BREAK_CHECK == 0 && hw->env.interrupted != NULL && hw->env.interrupted(hw->env.ctx)) return RBHW_BREAK;
    }
}