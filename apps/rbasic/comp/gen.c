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
 * @file gen.c
 * @brief RBASIC's code generator: each IR instruction in a few x86-64 instructions, or a call of the runtime (D331).
 *
 * The code does itself what is arithmetic and control: numbers moved and converted, INTEGER, LONG, SINGLE and DOUBLE
 * arithmetic and comparisons in general registers and SSE2, jumps, array elements, records' elements, calls of the
 * program's procedures. Each of those has a fast path for the usual case; whatever it does not decide itself (an
 * Overflow, a division by zero, an infinity, a subscript out of range) goes to an out-of-line stub that has the
 * runtime run the whole instruction as the interpreter does, which gives the result or the error QBasic gives. What
 * is not arithmetic (strings, RT's runtime functions, DIM, READ, events' statements) is always the runtime's: the
 * code calls EXEC with the instruction's index, and the runtime reads its operands from the cells as the interpreter
 * does. A new runtime function of the IR therefore needs nothing here.
 *
 * Registers: R15 the table, R14 the global cells, R13 the running procedure's cells, RBP its frame. RAX, RCX, RDX,
 * RSI, RDI, R8 to R11 and XMM0 to XMM2 are scratch within an instruction. RSP stays where the procedure's prologue
 * put it, 16-byte aligned, at all of its statements, so that the runtime can jump back into any of them.
 */

#include "comp/internal.h"
#include "comp/x64.h"

#include <stdlib.h>
#include <string.h>

/* Fixups: rel32s whose target is known later. */
enum
{
    FIX_INSN,  ///< An instruction of a procedure
    FIX_PROC,  ///< A procedure's entry
    FIX_SLOW,  ///< The slow stub of an instruction of a procedure
};

typedef struct
{
    size_t   at;
    uint32_t proc;
    uint32_t insn;
    uint8_t  kind;
} fixup;

/* What a value is while it is in a register: an INTEGER or a LONG in EAX, a SINGLE or a DOUBLE in XMM0. */
enum
{
    K_I16,
    K_I32,
    K_SNG,
    K_DBL,
};

typedef struct
{
    int     base;
    int32_t disp;
} mref;

typedef struct
{
    rbx_code            c;
    const rbir_program *p;
    rbx_options         o;
    bool                marks;
    bool                bad;    ///< Something the generator cannot translate
    uint32_t          **offs;   ///< Each procedure's instructions' offsets, and one past its last
    size_t             *entry;  ///< Each procedure's entry
    size_t            **slow;   ///< Each procedure's instructions' slow stubs, SIZE_MAX for none
    fixup              *fix;
    size_t              nfix, cfix;
    size_t              raise, dojump, exit;  ///< The shared stubs
    uint32_t            proc;                 ///< The procedure being written
    uint32_t            pc;                   ///< The instruction being written
} gen;

static void add_fix(gen *g, size_t at, uint8_t kind, uint32_t proc, uint32_t insn)
{
    if(g->nfix == g->cfix)
    {
        size_t cap = g->cfix ? g->cfix * 2 : 256;
        fixup *f   = realloc(g->fix, cap * sizeof *f);
        if(!f)
        {
            g->c.oom = true;
            return;
        }
        g->fix  = f;
        g->cfix = cap;
    }
    g->fix[g->nfix++] = (fixup){at, proc, insn, kind};
}

/** A jump to an instruction of the procedure being written. */
static void jump_insn(gen *g, int cc, uint32_t insn)
{
    size_t at = cc < 0 ? rbx_jmp(&g->c) : rbx_jcc(&g->c, cc);
    add_fix(g, at, FIX_INSN, g->proc, insn);
}

/** A jump to the slow stub of the instruction being written: the runtime runs it. */
static void slow(gen *g, int cc)
{
    size_t at = cc < 0 ? rbx_jmp(&g->c) : rbx_jcc(&g->c, cc);
    add_fix(g, at, FIX_SLOW, g->proc, g->pc);
    g->slow[g->proc][g->pc] = 0;  // wanted
}

static void jump_to(gen *g, int cc, size_t target)
{
    size_t at = cc < 0 ? rbx_jmp(&g->c) : rbx_jcc(&g->c, cc);
    rbx_patch(&g->c, at, target);
}

/** The table's context into RDI, for a call of the runtime. */
static void ctx_arg(gen *g) { rbx_load64(&g->c, RBX_RDI, RBX_R15, RBX_T_CTX); }

static void call_fn(gen *g, int fn) { rbx_call_mem(&g->c, RBX_R15, RBX_T_FN + 8 * fn); }

/** test eax, eax and the raise stub when it is not 0. */
static void check_error(gen *g)
{
    rbx_alu(&g->c, 0x85, false, RBX_RAX, RBX_RAX);
    jump_to(g, RBX_CC_NE, g->raise);
}

/** test rax, rax and the jump stub when it is not 0. */
static void check_jump(gen *g)
{
    rbx_alu(&g->c, 0x85, true, RBX_RAX, RBX_RAX);
    jump_to(g, RBX_CC_NE, g->dojump);
}

/** The runtime runs instruction pc of the running procedure. */
static void exec(gen *g, uint32_t pc)
{
    ctx_arg(g);
    rbx_mov_imm32(&g->c, RBX_RSI, pc);
    call_fn(g, RBX_FN_EXEC);
    check_error(g);
}

/* ---- Operands --------------------------------------------------------------------------------------------------- */

/** Where an operand's storage is; an indirect one's address is loaded into @p scratch. */
static mref operand(gen *g, int32_t op, int scratch)
{
    uint32_t slot = (uint32_t)op & RBIR_SLOT_MASK;
    if(slot >= (1u << 26)) g->bad = true;
    mref m = {(op & RBIR_GLOBAL) ? RBX_R14 : RBX_R13, (int32_t)(slot * 16)};
    if(op & RBIR_INDIRECT)
    {
        rbx_load64(&g->c, scratch, m.base, m.disp);
        m = (mref){scratch, 0};
    }
    return m;
}

/** The address an operand's cell holds: a fixed-length string's, a record's, an array descriptor's, in @p reg. */
static void object(gen *g, int32_t op, int reg)
{
    mref m = operand(g, op, reg);
    rbx_load64(&g->c, reg, m.base, m.disp);
}

static bool is_num(rbir_type t)
{ return t == RBIR_I16 || t == RBIR_I32 || t == RBIR_SNG || t == RBIR_DBL || t == RBIR_F32; }

static int kind_of(rbir_type t)
{ return t == RBIR_I16 ? K_I16 : t == RBIR_I32 ? K_I32 : t == RBIR_DBL ? K_DBL : K_SNG; }

static void xmm_zero(gen *g, int x) { rbx_sse_rr(&g->c, 0x66, 0x57, false, x, x); }  // xorpd

/** Loads an operand of type @p t: an INTEGER or a LONG sign-extended into @p gpr's 64 bits, a number into @p xmm. */
static int load(gen *g, int32_t op, rbir_type t, int gpr, int xmm, int scratch)
{
    mref m = operand(g, op, scratch);
    switch(t)
    {
        case RBIR_I16:
            rbx_loads16(&g->c, gpr, m.base, m.disp);
            rbx_movsxd(&g->c, gpr, gpr);
            return K_I16;
        case RBIR_I32:
            rbx_loads32(&g->c, gpr, m.base, m.disp);
            return K_I32;
        case RBIR_F32:
            rbx_sse_rm(&g->c, 0xF3, 0x5A, false, xmm, m.base, m.disp);  // cvtss2sd
            return K_SNG;
        default:
            rbx_sse_rm(&g->c, 0xF2, 0x10, false, xmm, m.base, m.disp);  // movsd
            return t == RBIR_DBL ? K_DBL : K_SNG;
    }
}

/** An INTEGER or a LONG in RAX made a DOUBLE in XMM0. */
static void int_to_double(gen *g) { rbx_sse_rr(&g->c, 0xF2, 0x2A, false, 0, RBX_RAX); }  // cvtsi2sd xmm0, eax

/** -0 made 0 in XMM0, as QBasic never gives a negative zero. */
static void positive_zero(gen *g)
{
    xmm_zero(g, 2);
    rbx_sse_rr(&g->c, 0xF2, 0x58, false, 0, 2);  // addsd xmm0, xmm2
}

/** To the slow stub when the DOUBLE in XMM0 is too large for a SINGLE, or is not finite: the runtime decides. */
static void single_range(gen *g)
{
    rbx_sse_rr(&g->c, 0x66, 0x7E, true, 0, RBX_R11);  // movq r11, xmm0
    rbx_bt(&g->c, 6, RBX_R11, 63);                    // btr r11, 63
    rbx_mov_imm64(&g->c, RBX_RCX, 0x47EFFFFFF0000000ULL);
    rbx_alu(&g->c, 0x39, true, RBX_R11, RBX_RCX);
    slow(g, RBX_CC_AE);
}

/** To the slow stub when the DOUBLE in XMM0 is an infinity or a NaN. */
static void finite(gen *g)
{
    rbx_sse_rr(&g->c, 0x66, 0x7E, true, 0, RBX_R11);  // movq r11, xmm0
    rbx_mov_imm64(&g->c, RBX_RCX, 0x7FF0000000000000ULL);
    rbx_alu(&g->c, 0x21, true, RBX_R11, RBX_RCX);
    rbx_alu(&g->c, 0x39, true, RBX_R11, RBX_RCX);
    slow(g, RBX_CC_E);
}

/**
 * Stores a value of kind @p k (RAX or XMM0) in operand @p op of type @p t, converted as QBasic converts: what the
 * conversion cannot decide alone (out of range, not finite) goes to the slow stub, which decides with the runtime.
 */
static void store(gen *g, int32_t op, rbir_type t, int k)
{
    bool fl = k == K_SNG || k == K_DBL;
    switch(t)
    {
        case RBIR_I16:
        case RBIR_I32:
        {
            bool wide = t == RBIR_I32;
            if(fl)
            {
                rbx_sse_rr(&g->c, 0xF2, 0x2D, true, RBX_RAX, 0);  // cvtsd2si rax, xmm0: to nearest, even
                k = K_I32 + 1;                                    // a 64-bit value to check
            }
            if((wide && k > K_I32) || (!wide && k != K_I16))
            {
                if(wide)
                    rbx_movsxd(&g->c, RBX_RCX, RBX_RAX);
                else
                    rbx_rr(&g->c, 0, true, 0x0FBF, RBX_RCX, RBX_RAX);  // movsx rcx, ax
                rbx_alu(&g->c, 0x39, true, RBX_RCX, RBX_RAX);
                slow(g, RBX_CC_NE);
            }
            mref m = operand(g, op, RBX_R10);
            if(wide)
                rbx_store32(&g->c, RBX_RAX, m.base, m.disp);
            else
                rbx_store16(&g->c, RBX_RAX, m.base, m.disp);
            return;
        }
        case RBIR_DBL:
        case RBIR_SNG:
            if(!fl)
                int_to_double(g);
            else if(t == RBIR_SNG && k == K_DBL)
            {
                single_range(g);
                positive_zero(g);
            }
            else if(t == RBIR_DBL && k == K_SNG)
                positive_zero(g);
            {
                mref m = operand(g, op, RBX_R10);
                rbx_sse_rm(&g->c, 0xF2, 0x11, false, 0, m.base, m.disp);  // movsd
            }
            return;
        case RBIR_F32:
        {
            if(!fl) int_to_double(g);
            single_range(g);
            rbx_sse_rr(&g->c, 0xF2, 0x5A, false, 0, 0);  // cvtsd2ss xmm0, xmm0
            xmm_zero(g, 2);
            rbx_sse_rr(&g->c, 0xF3, 0x58, false, 0, 2);  // addss xmm0, xmm2
            mref m = operand(g, op, RBX_R10);
            rbx_sse_rm(&g->c, 0xF3, 0x11, false, 0, m.base, m.disp);  // movss
            return;
        }
        default:
            g->bad = true;
            return;
    }
}

/* ---- Instructions ----------------------------------------------------------------------------------------------- */

static void gen_mov(gen *g, const rbir_insn *in)
{
    rbir_type t = (rbir_type)in->t, s = (rbir_type)in->t2;
    if(is_num(t) && is_num(s))
    {
        if(t == s && t != RBIR_F32)
        {
            // The same type is copied as it is, as the runtime's conversion of a number to its own type does
            mref src = operand(g, in->b, RBX_R8);
            if(t == RBIR_I16)
                rbx_loads16(&g->c, RBX_RAX, src.base, src.disp);
            else if(t == RBIR_I32)
                rbx_load32(&g->c, RBX_RAX, src.base, src.disp);
            else
                rbx_load64(&g->c, RBX_RAX, src.base, src.disp);
            mref dst = operand(g, in->a, RBX_R10);
            if(t == RBIR_I16)
                rbx_store16(&g->c, RBX_RAX, dst.base, dst.disp);
            else if(t == RBIR_I32)
                rbx_store32(&g->c, RBX_RAX, dst.base, dst.disp);
            else
                rbx_store64(&g->c, RBX_RAX, dst.base, dst.disp);
            return;
        }
        int k = load(g, in->b, s, RBX_RAX, 0, RBX_R8);
        store(g, in->a, t, k);
        return;
    }
    if(t == RBIR_PTR || t == RBIR_ARR)
    {
        mref src = operand(g, in->b, RBX_R8);
        rbx_load64(&g->c, RBX_RAX, src.base, src.disp);
        mref dst = operand(g, in->a, RBX_R10);
        rbx_store64(&g->c, RBX_RAX, dst.base, dst.disp);
        return;
    }
    exec(g, g->pc);
}

static void gen_ldk(gen *g, const rbir_insn *in)
{
    const rbir_const *k = &g->p->consts[in->b];
    switch((rbir_type)in->t)
    {
        case RBIR_I16:
        {
            mref m = operand(g, in->a, RBX_R10);
            rbx_store_imm16(&g->c, m.base, m.disp, (int16_t)k->i);
            return;
        }
        case RBIR_I32:
        {
            mref m = operand(g, in->a, RBX_R10);
            rbx_store_imm32(&g->c, m.base, m.disp, k->i);
            return;
        }
        case RBIR_SNG:
        case RBIR_DBL:
        {
            uint64_t bits;
            memcpy(&bits, &k->d, sizeof bits);
            rbx_mov_imm64(&g->c, RBX_RAX, bits);
            mref m = operand(g, in->a, RBX_R10);
            rbx_store64(&g->c, RBX_RAX, m.base, m.disp);
            return;
        }
        default:
            exec(g, g->pc);
            return;
    }
}

/** -1 in EAX when the condition is true, 0 when it is not: a comparison's INTEGER. */
static void truth(gen *g, int cc)
{
    rbx_setcc(&g->c, cc, RBX_RAX);
    rbx_movzx8(&g->c, RBX_RAX, RBX_RAX);
    rbx_unary(&g->c, false, 3, RBX_RAX);
    rbx_movsxd(&g->c, RBX_RAX, RBX_RAX);
}

/** A comparison of the numbers in XMM0 and XMM1, as C compares them: false with a NaN, but for <>. */
static void compare_doubles(gen *g, rbrt_op op)
{
    switch(op)
    {
        case RBRT_EQ:
        case RBRT_NE:
            rbx_sse_rr(&g->c, 0x66, 0x2E, false, 0, 1);  // ucomisd xmm0, xmm1
            rbx_setcc(&g->c, op == RBRT_EQ ? RBX_CC_E : RBX_CC_NE, RBX_RAX);
            rbx_setcc(&g->c, op == RBRT_EQ ? RBX_CC_NP : RBX_CC_P, RBX_RCX);
            rbx_movzx8(&g->c, RBX_RAX, RBX_RAX);
            rbx_movzx8(&g->c, RBX_RCX, RBX_RCX);
            rbx_alu(&g->c, op == RBRT_EQ ? 0x21 : 0x09, false, RBX_RAX, RBX_RCX);
            rbx_unary(&g->c, false, 3, RBX_RAX);
            rbx_movsxd(&g->c, RBX_RAX, RBX_RAX);
            return;
        case RBRT_LT:
        case RBRT_LE:
            rbx_sse_rr(&g->c, 0x66, 0x2E, false, 1, 0);  // ucomisd xmm1, xmm0
            truth(g, op == RBRT_LT ? RBX_CC_A : RBX_CC_AE);
            return;
        default:
            rbx_sse_rr(&g->c, 0x66, 0x2E, false, 0, 1);
            truth(g, op == RBRT_GT ? RBX_CC_A : RBX_CC_AE);
            return;
    }
}

static int int_cc(rbrt_op op)
{
    switch(op)
    {
        case RBRT_EQ:
            return RBX_CC_E;
        case RBRT_NE:
            return RBX_CC_NE;
        case RBRT_LT:
            return RBX_CC_L;
        case RBRT_LE:
            return RBX_CC_LE;
        case RBRT_GT:
            return RBX_CC_G;
        default:
            return RBX_CC_GE;
    }
}

/** An INTEGER's or a LONG's result in RAX checked against its type: to the slow stub when it does not fit. */
static void int_range(gen *g, bool wide)
{
    if(wide)
        rbx_movsxd(&g->c, RBX_RDX, RBX_RAX);
    else
        rbx_rr(&g->c, 0, true, 0x0FBF, RBX_RDX, RBX_RAX);  // movsx rdx, ax
    rbx_alu(&g->c, 0x39, true, RBX_RDX, RBX_RAX);
    slow(g, RBX_CC_NE);
}

/** A result that wraps, without /D: sign-extended from its type, as the machine's word holds it. */
static void int_wrap(gen *g, bool wide)
{
    if(wide)
        rbx_movsxd(&g->c, RBX_RAX, RBX_RAX);
    else
        rbx_movsx16(&g->c, RBX_RAX, RBX_RAX);
}

/** BIN: what the code does itself; false for what it leaves to the runtime. */
static bool gen_bin(gen *g, const rbir_insn *in)
{
    rbir_type t  = (rbir_type)in->t;
    rbrt_op   op = (rbrt_op)in->x;
    if(!is_num(t) || op == RBRT_POW) return false;
    int k = kind_of(t);
    if(k == K_I16 || k == K_I32)
    {
        bool wide = k == K_I32;
        load(g, in->b, t, RBX_RAX, 0, RBX_R8);
        load(g, in->c, t, RBX_RCX, 1, RBX_R9);
        int res = k;
        switch(op)
        {
            case RBRT_ADD:
            case RBRT_SUB:
            case RBRT_MUL:
                if(op == RBRT_MUL)
                    rbx_imul(&g->c, true, RBX_RAX, RBX_RCX);
                else
                    rbx_alu(&g->c, op == RBRT_ADD ? 0x01 : 0x29, true, RBX_RAX, RBX_RCX);
                if(g->o.checks)
                    int_range(g, wide);
                else
                    int_wrap(g, wide);
                break;
            case RBRT_IDIV:
            case RBRT_MOD:
                rbx_alu(&g->c, 0x85, true, RBX_RCX, RBX_RCX);
                slow(g, RBX_CC_E);
                rbx_byte(&g->c, 0x48);  // cqo
                rbx_byte(&g->c, 0x99);
                rbx_unary(&g->c, true, 7, RBX_RCX);  // idiv rcx
                if(op == RBRT_MOD)
                    rbx_mov64(&g->c, RBX_RAX, RBX_RDX);
                else
                    int_range(g, wide);
                break;
            case RBRT_AND:
                rbx_alu(&g->c, 0x21, false, RBX_RAX, RBX_RCX);
                break;
            case RBRT_OR:
                rbx_alu(&g->c, 0x09, false, RBX_RAX, RBX_RCX);
                break;
            case RBRT_XOR:
                rbx_alu(&g->c, 0x31, false, RBX_RAX, RBX_RCX);
                break;
            case RBRT_EQV:
                rbx_alu(&g->c, 0x31, false, RBX_RAX, RBX_RCX);
                rbx_unary(&g->c, false, 2, RBX_RAX);
                break;
            case RBRT_IMP:
                rbx_unary(&g->c, false, 2, RBX_RAX);
                rbx_alu(&g->c, 0x09, false, RBX_RAX, RBX_RCX);
                break;
            case RBRT_DIV:
                // INTEGER / INTEGER is a SINGLE, LONG / LONG a DOUBLE: exact in a DOUBLE
                rbx_sse_rr(&g->c, 0xF2, 0x2A, true, 0, RBX_RAX);  // cvtsi2sd xmm0, rax
                rbx_sse_rr(&g->c, 0xF2, 0x2A, true, 1, RBX_RCX);
                xmm_zero(g, 2);
                rbx_sse_rr(&g->c, 0x66, 0x2E, false, 1, 2);  // ucomisd xmm1, xmm2
                slow(g, RBX_CC_E);
                rbx_sse_rr(&g->c, 0xF2, 0x5E, false, 0, 1);  // divsd
                positive_zero(g);
                res = wide ? K_DBL : K_SNG;
                break;
            default:
                rbx_alu(&g->c, 0x39, true, RBX_RAX, RBX_RCX);
                truth(g, int_cc(op));
                res = K_I16;
                break;
        }
        // The logical operators work on 32 bits: their result sign-extended, as every value in RAX is
        if(op >= RBRT_AND && op <= RBRT_IMP) rbx_movsxd(&g->c, RBX_RAX, RBX_RAX);
        store(g, in->a, (rbir_type)in->t2, res);
        return true;
    }
    // SINGLE and DOUBLE: what is not +, -, *, / or a comparison works on LONGs, which the runtime does
    if(op > RBRT_DIV && op < RBRT_EQ) return false;
    load(g, in->b, t, RBX_RAX, 0, RBX_R8);
    load(g, in->c, t, RBX_RAX, 1, RBX_R9);
    if(op >= RBRT_EQ)
    {
        compare_doubles(g, op);
        store(g, in->a, (rbir_type)in->t2, K_I16);
        return true;
    }
    if(op == RBRT_DIV)
    {
        xmm_zero(g, 2);
        rbx_sse_rr(&g->c, 0x66, 0x2E, false, 1, 2);  // ucomisd xmm1, xmm2: a zero or a NaN divisor is the runtime's
        slow(g, RBX_CC_E);
    }
    static const uint8_t ops[] = {0x58, 0x5C, 0x59, 0x5E};  // addsd, subsd, mulsd, divsd
    rbx_sse_rr(&g->c, 0xF2, ops[op], false, 0, 1);
    finite(g);
    positive_zero(g);
    store(g, in->a, (rbir_type)in->t2, k);
    return true;
}

static bool gen_unary(gen *g, const rbir_insn *in)
{
    rbir_type t = (rbir_type)in->t;
    if(!is_num(t)) return false;
    int k = kind_of(t);
    if(in->op == RBIR_NOT)
    {
        if(k != K_I16 && k != K_I32) return false;
        load(g, in->b, t, RBX_RAX, 0, RBX_R8);
        rbx_unary(&g->c, false, 2, RBX_RAX);
        rbx_movsxd(&g->c, RBX_RAX, RBX_RAX);
        store(g, in->a, (rbir_type)in->t2, k);
        return true;
    }
    load(g, in->b, t, RBX_RAX, 0, RBX_R8);
    if(k == K_I16 || k == K_I32)
    {
        rbx_unary(&g->c, true, 3, RBX_RAX);  // neg rax
        if(g->o.checks)
            int_range(g, k == K_I32);
        else
            int_wrap(g, k == K_I32);
    }
    else
    {
        rbx_sse_rr(&g->c, 0x66, 0x7E, true, 0, RBX_RAX);  // movq rax, xmm0
        rbx_bt(&g->c, 7, RBX_RAX, 63);                    // btc rax, 63
        rbx_sse_rr(&g->c, 0x66, 0x6E, true, 0, RBX_RAX);  // movq xmm0, rax
        positive_zero(g);
    }
    store(g, in->a, (rbir_type)in->t2, k);
    return true;
}

static void gen_jz(gen *g, const rbir_insn *in)
{
    rbir_type t    = (rbir_type)in->t;
    bool      jz   = in->op == RBIR_JZ;
    mref      m    = operand(g, in->a, RBX_R8);
    uint32_t  dest = (uint32_t)in->b;
    switch(t)
    {
        case RBIR_I16:
            rbx_loads16(&g->c, RBX_RAX, m.base, m.disp);
            rbx_alu(&g->c, 0x85, false, RBX_RAX, RBX_RAX);
            jump_insn(g, jz ? RBX_CC_E : RBX_CC_NE, dest);
            return;
        case RBIR_I32:
            rbx_load32(&g->c, RBX_RAX, m.base, m.disp);
            rbx_alu(&g->c, 0x85, false, RBX_RAX, RBX_RAX);
            jump_insn(g, jz ? RBX_CC_E : RBX_CC_NE, dest);
            return;
        case RBIR_F32:
        case RBIR_SNG:
        case RBIR_DBL:
        {
            if(t == RBIR_F32)
                rbx_sse_rm(&g->c, 0xF3, 0x10, false, 0, m.base, m.disp);  // movss
            else
                rbx_sse_rm(&g->c, 0xF2, 0x10, false, 0, m.base, m.disp);
            xmm_zero(g, 1);
            rbx_sse_rr(&g->c, t == RBIR_F32 ? 0 : 0x66, 0x2E, false, 0, 1);  // ucomiss / ucomisd
            // Zero: equal and ordered; a NaN is not zero
            if(jz)
            {
                size_t skip = rbx_jcc(&g->c, RBX_CC_P);
                jump_insn(g, RBX_CC_E, dest);
                rbx_patch(&g->c, skip, g->c.len);
            }
            else
            {
                jump_insn(g, RBX_CC_P, dest);
                jump_insn(g, RBX_CC_NE, dest);
            }
            return;
        }
        default:
            g->bad = true;
            return;
    }
}

static void gen_elem(gen *g, const rbir_insn *in)
{
    uint32_t nd = in->x;
    object(g, in->b, RBX_RSI);  // the descriptor
    // Not dimensioned, or with other dimensions: the runtime says so
    rbx_rm(&g->c, 0, false, 0x0FB6, RBX_RAX, RBX_RSI, (int32_t)offsetof(rbir_array, ndims));  // movzx eax, byte
    rbx_cmp_imm(&g->c, false, RBX_RAX, (int32_t)nd);
    slow(g, RBX_CC_NE);
    rbx_load64(&g->c, RBX_RAX, RBX_RSI, (int32_t)offsetof(rbir_array, data));
    rbx_alu(&g->c, 0x85, true, RBX_RAX, RBX_RAX);
    slow(g, RBX_CC_E);
    const int32_t lower = (int32_t)offsetof(rbir_array, lower), upper = (int32_t)offsetof(rbir_array, upper);
    for(uint32_t d = 0; d < nd; d++)
    {
        mref s = operand(g, in->c + (int32_t)d, RBX_R8);
        rbx_loads16(&g->c, RBX_RAX, s.base, s.disp);
        rbx_rm(&g->c, 0, false, 0x2B, RBX_RAX, RBX_RSI, lower + 4 * (int32_t)d);  // sub eax, lower
        if(g->o.checks || d + 1 < nd)
        {
            rbx_load32(&g->c, RBX_RDX, RBX_RSI, upper + 4 * (int32_t)d);
            rbx_rm(&g->c, 0, false, 0x2B, RBX_RDX, RBX_RSI, lower + 4 * (int32_t)d);  // edx = extent - 1
        }
        if(g->o.checks)
        {
            rbx_alu(&g->c, 0x39, false, RBX_RAX, RBX_RDX);
            slow(g, RBX_CC_A);
        }
        rbx_movsxd(&g->c, RBX_RAX, RBX_RAX);
        if(d == 0)
            rbx_mov64(&g->c, RBX_RCX, RBX_RAX);
        else
        {
            rbx_imul(&g->c, true, RBX_RAX, RBX_R11);
            rbx_alu(&g->c, 0x01, true, RBX_RCX, RBX_RAX);
        }
        if(d + 1 < nd)
        {
            rbx_add_imm(&g->c, false, RBX_RDX, 1);
            rbx_movsxd(&g->c, RBX_RDX, RBX_RDX);
            if(d == 0)
                rbx_mov64(&g->c, RBX_R11, RBX_RDX);
            else
                rbx_imul(&g->c, true, RBX_R11, RBX_RDX);
        }
    }
    rbx_load32(&g->c, RBX_RAX, RBX_RSI, (int32_t)offsetof(rbir_array, esize));
    rbx_imul(&g->c, true, RBX_RCX, RBX_RAX);
    rbx_rm(&g->c, 0, true, 0x03, RBX_RCX, RBX_RSI, (int32_t)offsetof(rbir_array, data));  // add rcx, data
    mref a = operand(g, in->a, RBX_R10);
    rbx_store64(&g->c, RBX_RCX, a.base, a.disp);
}

static void gen_fld(gen *g, const rbir_insn *in)
{
    object(g, in->b, RBX_RAX);
    rbx_lea(&g->c, RBX_RAX, RBX_RAX, in->c);
    mref a = operand(g, in->a, RBX_R10);
    rbx_store64(&g->c, RBX_RAX, a.base, a.disp);
}

static void gen_on(gen *g, const rbir_insn *in, const rbir_insn *code)
{
    uint32_t after = g->pc + 1 + (uint32_t)in->b;
    mref     m     = operand(g, in->a, RBX_R8);
    rbx_loads16(&g->c, RBX_RAX, m.base, m.disp);
    rbx_cmp_imm(&g->c, false, RBX_RAX, 255);
    size_t ok = rbx_jcc(&g->c, RBX_CC_BE);  // below 0 or above 255: Illegal function call
    rbx_mov_imm32(&g->c, RBX_RAX, RB_ERR_ILLEGAL_FUNCTION_CALL);
    jump_to(g, -1, g->raise);
    rbx_patch(&g->c, ok, g->c.len);
    rbx_alu(&g->c, 0x85, false, RBX_RAX, RBX_RAX);
    jump_insn(g, RBX_CC_E, after);
    rbx_cmp_imm(&g->c, false, RBX_RAX, in->b);
    jump_insn(g, RBX_CC_A, after);
    if(in->x)
    {
        ctx_arg(g);
        rbx_mov_imm32(&g->c, RBX_RSI, after);
        call_fn(g, RBX_FN_GOSUB);
        check_error(g);
        m = operand(g, in->a, RBX_R8);
        rbx_loads16(&g->c, RBX_RAX, m.base, m.disp);
    }
    for(int32_t k = 1; k <= in->b; k++)
    {
        rbx_cmp_imm(&g->c, false, RBX_RAX, k);
        jump_insn(g, RBX_CC_E, (uint32_t)code[g->pc + (uint32_t)k].a);
    }
    jump_insn(g, -1, after);
}

static void gen_call(gen *g, const rbir_insn *in, const rbir_insn *code)
{
    for(int32_t i = 0; i < in->b; i++)
    {
        const rbir_insn *arg = &code[g->pc + 1 + (uint32_t)i];
        rbir_type        t   = (rbir_type)arg->t;
        if(t == RBIR_FIX || t == RBIR_REC || t == RBIR_ARR)
            object(g, arg->a, RBX_RAX);
        else
        {
            mref m = operand(g, arg->a, RBX_RAX);
            rbx_lea(&g->c, RBX_RAX, m.base, m.disp);
        }
        rbx_store64(&g->c, RBX_RAX, RBX_RSP, 16 + 8 * i);
    }
    if(in->c != RBIR_NO_OP)
    {
        mref m = operand(g, in->c, RBX_RAX);
        rbx_lea(&g->c, RBX_RAX, m.base, m.disp);
    }
    else
        rbx_alu(&g->c, 0x31, false, RBX_RAX, RBX_RAX);
    rbx_store64(&g->c, RBX_RAX, RBX_RSP, 0);
    rbx_mov_imm32(&g->c, RBX_RAX, in->t);
    rbx_store64(&g->c, RBX_RAX, RBX_RSP, 8);
    if((uint32_t)in->a >= g->p->nprocs || in->a == 0)
    {
        g->bad = true;
        return;
    }
    add_fix(g, rbx_call(&g->c), FIX_PROC, (uint32_t)in->a, 0);
    check_error(g);
}

/** A call of the runtime that returns where to go: the jump stub when it is not 0, or always. */
static void control(gen *g, int fn, int32_t a, int32_t b, bool always)
{
    ctx_arg(g);
    rbx_mov_imm32(&g->c, RBX_RSI, (uint32_t)a);
    rbx_mov_imm32(&g->c, RBX_RDX, (uint32_t)b);
    call_fn(g, fn);
    if(always)
        jump_to(g, -1, g->dojump);
    else
        check_jump(g);
}

static void gen_insn(gen *g, const rbir_insn *in, const rbir_insn *code, bool main)
{
    switch((rbir_opcode)in->op)
    {
        case RBIR_NOP:
        case RBIR_ARG:
            return;
        case RBIR_STMT:
            rbx_store_imm32(&g->c, RBX_R15, RBX_T_STMT, in->a);
            if(g->marks) control(g, RBX_FN_MARK, in->a, (int32_t)g->pc, false);
            return;
        case RBIR_MOV:
            gen_mov(g, in);
            return;
        case RBIR_LDK:
            gen_ldk(g, in);
            return;
        case RBIR_ELEM:
            gen_elem(g, in);
            return;
        case RBIR_FLD:
            gen_fld(g, in);
            return;
        case RBIR_BIN:
            if(!gen_bin(g, in)) exec(g, g->pc);
            return;
        case RBIR_NEG:
        case RBIR_NOT:
            if(!gen_unary(g, in)) exec(g, g->pc);
            return;
        case RBIR_JMP:
            jump_insn(g, -1, (uint32_t)in->a);
            return;
        case RBIR_JZ:
        case RBIR_JNZ:
            gen_jz(g, in);
            return;
        case RBIR_GOSUB:
            ctx_arg(g);
            rbx_mov_imm32(&g->c, RBX_RSI, g->pc + 1);
            call_fn(g, RBX_FN_GOSUB);
            check_error(g);
            jump_insn(g, -1, (uint32_t)in->a);
            return;
        case RBIR_RETURN:
            control(g, RBX_FN_RETURN, in->a, 0, true);
            return;
        case RBIR_ON:
            gen_on(g, in, code);
            return;
        case RBIR_CALL:
            gen_call(g, in, code);
            return;
        case RBIR_RET:
            if(main)
            {
                control(g, RBX_FN_END, RBIR_END_MODULE, 0, true);
                return;
            }
            ctx_arg(g);
            call_fn(g, RBX_FN_LEAVE);
            rbx_load64(&g->c, RBX_R13, RBX_RBP, -8);
            rbx_byte(&g->c, 0xC9);  // leave
            rbx_byte(&g->c, 0xC3);  // ret
            return;
        case RBIR_END:
            control(g, RBX_FN_END, in->x, 0, true);
            return;
        case RBIR_ONERROR:
            control(g, RBX_FN_ONERROR, in->a, 0, false);
            return;
        case RBIR_RESUME:
            control(g, RBX_FN_RESUME, in->x, in->a, true);
            return;
        default:
            // RT, DIM, ERASE, BOUND, SWAP, READ, RESTORE, MATH, ONEVENT, EVENT and what comes: the runtime's
            exec(g, g->pc);
            return;
    }
}

/** A procedure: its prologue, its instructions, and its slow stubs after them. */
static void gen_proc(gen *g, uint32_t index)
{
    const rbir_proc *proc = g->p->procs[index];
    bool             main = index == 0;
    g->proc               = index;
    // Procedures start at 16 bytes
    while(g->c.len % 16) rbx_byte(&g->c, 0xCC);
    g->entry[index] = g->c.len;
    rbx_layout l    = rbx_frame_layout(proc);
    rbx_push(&g->c, RBX_RBP);
    rbx_mov64(&g->c, RBX_RBP, RBX_RSP);
    if(main)
    {
        rbx_rr(&g->c, 0, true, 0x81, 5, RBX_RSP);  // sub rsp, out
        rbx_u32(&g->c, l.out);
        rbx_load64(&g->c, RBX_R13, RBX_R15, RBX_T_MAIN_CELLS);
        rbx_store64(&g->c, RBX_RSP, RBX_R15, RBX_T_MAIN_SP);
        rbx_store64(&g->c, RBX_RBP, RBX_R15, RBX_T_MAIN_BP);
    }
    else
    {
        rbx_push(&g->c, RBX_R13);
        rbx_rr(&g->c, 0, true, 0x81, 5, RBX_RSP);  // sub rsp, frame
        rbx_u32(&g->c, l.frame);
        rbx_lea(&g->c, RBX_R13, RBX_RSP, (int32_t)l.out);
        ctx_arg(g);
        rbx_mov_imm32(&g->c, RBX_RSI, index);
        rbx_mov64(&g->c, RBX_RDX, RBX_R13);
        rbx_lea(&g->c, RBX_RCX, RBX_RBP, 16);
        rbx_mov64(&g->c, RBX_R8, RBX_RSP);
        rbx_mov64(&g->c, RBX_R9, RBX_RBP);
        call_fn(g, RBX_FN_ENTER);
        rbx_alu(&g->c, 0x85, false, RBX_RAX, RBX_RAX);
        size_t body = rbx_jcc(&g->c, RBX_CC_E);
        // The frame could not be made: the error is the caller's statement's
        rbx_load64(&g->c, RBX_R13, RBX_RBP, -8);
        rbx_byte(&g->c, 0xC9);
        rbx_byte(&g->c, 0xC3);
        rbx_patch(&g->c, body, g->c.len);
    }
    for(uint32_t pc = 0; pc < proc->ncode; pc++)
    {
        g->pc               = pc;
        g->offs[index][pc]  = (uint32_t)g->c.len;
        const rbir_insn *in = &proc->code[pc];
        gen_insn(g, in, proc->code, main);
    }
    g->offs[index][proc->ncode] = (uint32_t)g->c.len;
    // A procedure's code that runs off its end (it should not): its end, as RET or END MODULE
    if(main)
        control(g, RBX_FN_END, RBIR_END_MODULE, 0, true);
    else
    {
        ctx_arg(g);
        call_fn(g, RBX_FN_LEAVE);
        rbx_load64(&g->c, RBX_R13, RBX_RBP, -8);
        rbx_byte(&g->c, 0xC9);
        rbx_byte(&g->c, 0xC3);
    }
    // The slow stubs: the runtime runs the instruction, then the code goes on after it
    for(uint32_t pc = 0; pc < proc->ncode; pc++)
    {
        if(g->slow[index][pc] == SIZE_MAX) continue;
        g->slow[index][pc] = g->c.len;
        g->pc              = pc;
        exec(g, pc);
        jump_insn(g, -1, pc + 1);
    }
}

static void stubs(gen *g)
{
    // The entry: int entry(rbx_table *t)
    static const int saved[] = {RBX_RBX, RBX_RBP, RBX_R12, RBX_R13, RBX_R14, RBX_R15};
    for(int i = 0; i < 6; i++) rbx_push(&g->c, saved[i]);
    rbx_rr(&g->c, 0, true, 0x83, 5, RBX_RSP);  // sub rsp, 8
    rbx_byte(&g->c, 8);
    rbx_mov64(&g->c, RBX_R15, RBX_RDI);
    rbx_store64(&g->c, RBX_RSP, RBX_R15, RBX_T_ENTRY_SP);
    rbx_load64(&g->c, RBX_R14, RBX_R15, RBX_T_GLOBALS);
    add_fix(g, rbx_call(&g->c), FIX_PROC, 0, 0);
    // The exit, where the runtime sends the program when it ends
    g->exit = g->c.len;
    rbx_rr(&g->c, 0, true, 0x83, 0, RBX_RSP);  // add rsp, 8
    rbx_byte(&g->c, 8);
    for(int i = 5; i >= 0; i--) rbx_pop(&g->c, saved[i]);
    rbx_byte(&g->c, 0xC3);
    // The jump: RAX the address, the stack, the frame and the cells from the table
    g->dojump = g->c.len;
    rbx_load64(&g->c, RBX_RSP, RBX_R15, RBX_T_JUMP_SP);
    rbx_load64(&g->c, RBX_RBP, RBX_R15, RBX_T_JUMP_BP);
    rbx_load64(&g->c, RBX_R13, RBX_R15, RBX_T_JUMP_CELLS);
    rbx_jmp_reg(&g->c, RBX_RAX);
    // An error, its number in EAX: the runtime says where to go
    g->raise = g->c.len;
    ctx_arg(g);
    rbx_rr(&g->c, 0, false, 0x89, RBX_RAX, RBX_RSI);  // mov esi, eax
    call_fn(g, RBX_FN_RAISE);
    jump_to(g, -1, g->dojump);
}

/** Whether a program's marks call the runtime: events and music checked between statements, as D319 asks. */
static bool needs_marks(const rbir_program *p, const rbx_options *o)
{
    if(o->checks || o->count) return true;
    for(uint32_t i = 0; i < p->nprocs; i++)
        for(uint32_t pc = 0; pc < p->procs[i]->ncode; pc++)
        {
            const rbir_insn *in = &p->procs[i]->code[pc];
            if(in->op == RBIR_ONEVENT || in->op == RBIR_EVENT) return true;
            if(in->op == RBIR_RT && (in->b == RBIR_RT_PLAY || in->b == RBIR_RT_SOUND)) return true;
        }
    return false;
}

static void free_gen(gen *g)
{
    for(uint32_t i = 0; i < g->p->nprocs; i++)
    {
        if(g->offs) free(g->offs[i]);
        if(g->slow) free(g->slow[i]);
    }
    free(g->offs);
    free(g->slow);
    free(g->entry);
    free(g->fix);
    free(g->c.p);
}

/** Appends bytes to a section being made; false if out of memory. */
static bool append(uint8_t **buf, size_t *len, const void *data, size_t n)
{
    uint8_t *p = realloc(*buf, *len + n);
    if(!p) return false;
    if(n) memcpy(p + *len, data, n);
    *buf = p;
    *len += n;
    return true;
}

static bool align(uint8_t **buf, size_t *len, size_t to)
{
    static const uint8_t zero[16] = {0};
    return append(buf, len, zero, (to - *len % to) % to);
}

bool rbx_compile(const rbir_program *ir, const rbf_program *src, const char *name, const rbx_options *options,
                 uint8_t **section, size_t *size)
{
    gen g = {.p = ir};
    if(options) g.o = *options;
    g.marks = needs_marks(ir, &g.o);
    g.offs  = calloc(ir->nprocs, sizeof *g.offs);
    g.slow  = calloc(ir->nprocs, sizeof *g.slow);
    g.entry = calloc(ir->nprocs, sizeof *g.entry);
    bool ok = g.offs && g.slow && g.entry && ir->nprocs > 0;
    for(uint32_t i = 0; ok && i < ir->nprocs; i++)
    {
        g.offs[i] = calloc((size_t)ir->procs[i]->ncode + 1, sizeof **g.offs);
        g.slow[i] = malloc(((size_t)ir->procs[i]->ncode + 1) * sizeof **g.slow);
        ok        = g.offs[i] && g.slow[i];
        if(ok)
            for(uint32_t pc = 0; pc <= ir->procs[i]->ncode; pc++) g.slow[i][pc] = SIZE_MAX;
    }
    if(!ok)
    {
        if(g.offs) free_gen(&g);
        return false;
    }
    stubs(&g);
    for(uint32_t i = 0; i < ir->nprocs; i++) gen_proc(&g, i);
    for(size_t i = 0; i < g.nfix; i++)
    {
        const fixup *f = &g.fix[i];
        size_t       target;
        switch(f->kind)
        {
            case FIX_INSN:
                target = f->insn <= ir->procs[f->proc]->ncode ? g.offs[f->proc][f->insn] : (g.bad = true, 0);
                break;
            case FIX_PROC:
                target = g.entry[f->proc];
                break;
            default:
                target = g.slow[f->proc][f->insn];
                break;
        }
        rbx_patch(&g.c, f->at, target);
    }
    if(g.c.oom || g.bad)
    {
        free_gen(&g);
        return false;
    }

    // The section: its header, the code, the IR, the offsets and the names
    rbx_header h = {.version = RBX_VERSION};
    memcpy(h.magic, RBX_MAGIC, sizeof h.magic);
    h.flags        = (g.o.checks ? RBX_HF_CHECKS : 0) | (g.marks ? RBX_HF_MARKS : 0);
    h.frame_record = sizeof(rbx_frame);
    h.array_size   = sizeof(rbir_array);
    h.main_out     = rbx_frame_layout(ir->procs[0]).out;
    h.exit         = (uint32_t)g.exit;
    uint8_t *buf   = NULL;
    size_t   len   = 0;
    size_t   irlen = 0;
    uint8_t *irbuf = rbx_ir_save(ir, &irlen);
    ok             = irbuf && append(&buf, &len, &h, sizeof h) && align(&buf, &len, 16);
    h.code         = (uint32_t)len;
    h.code_size    = (uint32_t)g.c.len;
    ok             = ok && append(&buf, &len, g.c.p, g.c.len) && align(&buf, &len, 8);
    h.ir           = (uint32_t)len;
    h.ir_size      = (uint32_t)irlen;
    ok             = ok && append(&buf, &len, irbuf, irlen) && align(&buf, &len, 4);
    h.offsets      = (uint32_t)len;
    for(uint32_t i = 0; ok && i < ir->nprocs; i++)
        ok = append(&buf, &len, g.offs[i], ((size_t)ir->procs[i]->ncode + 1) * sizeof(uint32_t));
    h.names = (uint32_t)len;
    ok      = ok && append(&buf, &len, name ? name : "", strlen(name ? name : "") + 1);
    for(uint32_t i = 0; ok && src && i < src->nprocs; i++)
    {
        const char *n = src->procs[i]->name != RBF_NO_NAME ? rbf_names_text(src->names, src->procs[i]->name) : "";
        ok            = append(&buf, &len, n, strlen(n) + 1);
    }
    h.names_size = (uint32_t)(len - h.names);
    h.size       = (uint32_t)len;
    free(irbuf);
    free_gen(&g);
    if(!ok || len > UINT32_MAX)
    {
        free(buf);
        return false;
    }
    memcpy(buf, &h, sizeof h);
    *section = buf;
    *size    = len;
    return true;
}