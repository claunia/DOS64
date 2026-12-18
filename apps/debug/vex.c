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
 * @file vex.c
 * @brief The AVX forms of SSE instructions, which the decoder and the assembler share.
 *
 * Most AVX instructions are their SSE instructions with a VEX prefix: V before the name, and, for those that combine
 * two sources into a destination, the first source in VEX.vvvv, so that the destination is no longer a source.
 * Moves, conversions to and from general registers, comparisons that only set flags and the instructions of one
 * source keep two operands; stores keep theirs.
 */

#include <stdio.h>
#include <string.h>

#include "tables.h"

/** SSE instructions that keep two operands with VEX: they have one source. */
static const char *const one_source[] = {
    "MOVAPS",    "MOVAPD",   "MOVUPS",   "MOVUPD",          "MOVDQA",    "MOVDQU",    "MOVNTPS",   "MOVNTPD",
    "MOVNTDQ",   "MOVNTDQA", "LDDQU",    "MOVDDUP",         "MOVSLDUP",  "MOVSHDUP",  "MOVD",      "MOVQ",
    "MOVMSKPS",  "MOVMSKPD", "PMOVMSKB", "MASKMOVDQU",      "CVTDQ2PS",  "CVTPS2DQ",  "CVTTPS2DQ", "CVTPS2PD",
    "CVTPD2PS",  "CVTDQ2PD", "CVTPD2DQ", "CVTTPD2DQ",       "CVTSS2SI",  "CVTSD2SI",  "CVTTSS2SI", "CVTTSD2SI",
    "UCOMISS",   "UCOMISD",  "COMISS",   "COMISD",          "SQRTPS",    "SQRTPD",    "RSQRTPS",   "RCPPS",
    "PSHUFD",    "PSHUFHW",  "PSHUFLW",  "PTEST",           "PABSB",     "PABSW",     "PABSD",     "PHMINPOSUW",
    "ROUNDPS",   "ROUNDPD",  "AESIMC",   "AESKEYGENASSIST", "PCMPESTRM", "PCMPESTRI", "PCMPISTRM", "PCMPISTRI",
    "EXTRACTPS", "PEXTRB",   "PEXTRW",   "PEXTRD",          "PEXTRQ",
};

/** SSE instructions whose VEX form is 128-bit only: VEX.L set makes them no instructions. */
static const char *const only_128[] = {
    "MOVD",      "MOVQ",      "MOVHPS",    "MOVHPD",    "MOVLPS",     "MOVLPD",  "MOVHLPS",
    "MOVLHPS",   "PEXTRB",    "PEXTRW",    "PEXTRD",    "PEXTRQ",     "PINSRB",  "PINSRW",
    "PINSRD",    "PINSRQ",    "EXTRACTPS", "INSERTPS",  "PHMINPOSUW", "AESIMC",  "AESKEYGENASSIST",
    "PCMPESTRM", "PCMPESTRI", "PCMPISTRM", "PCMPISTRI", "MASKMOVDQU", "LDMXCSR", "STMXCSR",
};

static bool is_only_128(const char *name)
{
    for(unsigned i = 0; i < sizeof(only_128) / sizeof(only_128[0]); i++)
        if(!strcmp(name, only_128[i])) return true;

    return false;
}

static bool has_one_source(const char *name)
{
    if(!strncmp(name, "PMOVSX", 6) || !strncmp(name, "PMOVZX", 6)) return true;

    for(unsigned i = 0; i < sizeof(one_source) / sizeof(one_source[0]); i++)
        if(!strcmp(name, one_source[i])) return true;

    return false;
}

/** "A~B" or "A^B" with V before each name. */
static void v_names(const char *name, char *out, size_t size)
{
    size_t n = 0;

    out[n++] = 'V';

    for(const char *p = name; *p && n + 2 < size; p++)
    {
        out[n++] = *p;

        if(*p == '~' || *p == '^') out[n++] = 'V';
    }

    out[n] = '\0';
}

bool x86_vexify(const char *entry, char *out, size_t size)
{
    char        name[32], operands[48] = "", flags[16] = "";
    const char *bar = strchr(entry, '|');

    if(!bar) return false;

    snprintf(name, sizeof(name), "%.*s", (int)(bar - entry), entry);

    const char *second = strchr(bar + 1, '|');

    if(second)
    {
        snprintf(operands, sizeof(operands), "%.*s", (int)(second - bar - 1), bar + 1);
        snprintf(flags, sizeof(flags), "%s", second + 1);
    }
    else
        snprintf(operands, sizeof(operands), "%s", bar + 1);

    // MMX, XMM0 implied (BLENDV's VEX forms are other opcodes), no vector register, SHA: no VEX form.
    if(strpbrk(operands, "PQN") || strstr(operands, "XMM0") || !strncmp(name, "SHA", 3)) return false;
    if(!strpbrk(operands, "VWU")) return false;

    char vname[48];

    v_names(name, vname, sizeof(vname));

    // The base name, for the one-source list: the first of "A~B" or "A^B".
    char base[32];

    snprintf(base, sizeof(base), "%s", name);
    base[strcspn(base, "~^")] = '\0';

    char result[64];

    // Shifts by an immediate: VEX.vvvv is the destination.
    if(operands[0] == 'U' && strstr(operands, "Ib")) snprintf(result, sizeof(result), "Hx,%s", operands);
    // MOVSS and MOVSD: a source in VEX.vvvv only between registers.
    else if(!strcmp(base, "MOVSS") || !strcmp(base, "MOVSD"))
    {
        if(operands[0] == 'V')
            snprintf(result, sizeof(result), "Vx,Hm,%s", operands + 3);
        else
            snprintf(result, sizeof(result), "%.*s,Hm,Vx", (int)strcspn(operands, ","), operands);
    }
    // One source, a store or a general register first: as they are.
    else if(operands[0] != 'V' || has_one_source(base))
        snprintf(result, sizeof(result), "%s", operands);
    else
    {
        // The first source in VEX.vvvv, the size of the destination.
        size_t first = strcspn(operands, ",");

        snprintf(result, sizeof(result), "%.*s,Hx%s", (int)first, operands, operands + first);
    }

    // l0: VEX.L must be clear.
    if(is_only_128(base))
    {
        size_t n = strlen(flags);

        snprintf(flags + n, sizeof(flags) - n, "%sl0", n ? "," : "");
    }

    snprintf(out, size, "%s|%s%s%s", vname, result, flags[0] ? "|" : "", flags);
    return true;
}