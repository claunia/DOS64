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
 * @file vregs.c
 * @brief The debugged program's vector registers as DEBUG writes them: .VR's text, and the lines of the full-screen
 * view's registers pane.
 *
 * Vector registers are written most significant part first, as numbers are, in groups of 32 bits at the prompt and of
 * 64 bits in the pane, whose 23 columns hold "ZMM31 " and 16 digits. Only the widest registers the processor has are
 * listed: ZMM0 to ZMM31 with AVX-512, YMM0 to YMM15 with AVX, else XMM0 to XMM15, as each holds the narrower ones. The
 * x87 registers are ST(0) to ST(7), in the order of the stack, with their values; MMn is physical register n.
 */

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "vregs.h"

#define PANE_NAME "%-5s "

static uint64_t quad(const uint8_t *at)
{
    uint64_t value = 0;

    for(unsigned i = 0; i < 8; i++) value |= (uint64_t)at[i] << (8 * i);

    return value;
}

static uint32_t dword(const uint8_t *at) { return (uint32_t)quad(at); }

double vr_extended(const uint8_t bytes[10])
{
    uint64_t mantissa = quad(bytes);
    unsigned top      = (unsigned)bytes[8] | (unsigned)bytes[9] << 8;
    int      exponent = (int)(top & 0x7FFF);
    double   sign     = top & 0x8000 ? -1.0 : 1.0;

    if(exponent == 0x7FFF) return mantissa << 1 ? NAN : sign * INFINITY;
    if(!exponent) exponent = 1;  // A denormal: the integer bit is clear, the exponent the smallest.

    return sign * ldexp((double)mantissa, exponent - 16383 - 63);
}

/** The widest registers there are: their bytes, their name's letter and how many. */
static unsigned vector_bytes(const dos64_debug_vectors *v)
{ return v->present & DOS64_VECTORS_AVX512 ? 64 : v->present & DOS64_VECTORS_AVX ? 32 : 16; }

static const char *vector_prefix(unsigned bytes) { return bytes == 64 ? "ZMM" : bytes == 32 ? "YMM" : "XMM"; }

static unsigned vector_count(const dos64_debug_vectors *v) { return v->present & DOS64_VECTORS_AVX512 ? 32 : 16; }

/** MMX register @p n: physical register n, ST((n - top) mod 8). */
static uint64_t mmx(const dos64_debug_vectors *v, unsigned n)
{
    unsigned top = (v->fsw >> 11) & 7;

    return quad(v->st[(n - top) & 7]);
}

// ----- The registers pane

enum
{
    LINE_FCW,
    LINE_FSW,
    LINE_FTW,
    LINE_FOP,
    LINE_FIP,
    LINE_FDP,
    LINE_ST,
    LINE_MXCSR = LINE_ST + 8,
    LINE_VECTORS,
};

size_t vr_lines(const dos64_debug_vectors *v)
{
    size_t lines = LINE_VECTORS + vector_count(v) * (vector_bytes(v) / 8);

    return v->present & DOS64_VECTORS_AVX512 ? lines + 8 : lines;
}

bool vr_line(const dos64_debug_vectors *v, size_t index, char *out, size_t size)
{
    if(index >= vr_lines(v)) return false;

    switch(index)
    {
        case LINE_FCW:
            snprintf(out, size, " " PANE_NAME "%04X", "FCW", v->fcw);
            return true;
        case LINE_FSW:
            snprintf(out, size, " " PANE_NAME "%04X", "FSW", v->fsw);
            return true;
        case LINE_FTW:
            snprintf(out, size, " " PANE_NAME "%02X", "FTW", v->ftw);
            return true;
        case LINE_FOP:
            snprintf(out, size, " " PANE_NAME "%04X", "FOP", v->fop);
            return true;
        case LINE_FIP:
            snprintf(out, size, " " PANE_NAME "%016llX", "FIP", (unsigned long long)v->fip);
            return true;
        case LINE_FDP:
            snprintf(out, size, " " PANE_NAME "%016llX", "FDP", (unsigned long long)v->fdp);
            return true;
        case LINE_MXCSR:
            snprintf(out, size, " " PANE_NAME "%04X", "MXCSR", (unsigned)v->mxcsr);
            return true;
        default:
            break;
    }

    if(index < LINE_MXCSR)
    {
        char name[8];

        snprintf(name, sizeof(name), "ST%u", (unsigned)(index - LINE_ST));
        snprintf(out, size, " " PANE_NAME "%.10g", name, vr_extended(v->st[index - LINE_ST]));
        return true;
    }

    size_t   at     = index - LINE_VECTORS;
    unsigned bytes  = vector_bytes(v);
    unsigned quads  = bytes / 8;
    size_t   vector = vector_count(v) * quads;

    if(at >= vector)
    {
        char name[8];

        snprintf(name, sizeof(name), "K%u", (unsigned)(at - vector));
        snprintf(out, size, " " PANE_NAME "%016llX", name, (unsigned long long)v->k[at - vector]);
        return true;
    }

    // The most significant quadword first, on the line with the register's name.
    unsigned reg = (unsigned)(at / quads), part = (unsigned)(at % quads);
    char     name[8] = "";

    if(!part) snprintf(name, sizeof(name), "%s%u", vector_prefix(bytes), reg);

    snprintf(out, size, " " PANE_NAME "%016llX", name, (unsigned long long)quad(v->zmm[reg] + 8 * (quads - 1 - part)));
    return true;
}

// ----- .VR

/** A vector register's @p bytes, 32 bits a group, the most significant first. */
static void print_dwords(const uint8_t *bytes, unsigned count, FILE *out)
{
    for(unsigned i = count; i-- > 0;) fprintf(out, "%08X%s", (unsigned)dword(bytes + 4 * i), i ? " " : "");
}

static void print_vector(const dos64_debug_vectors *v, unsigned reg, unsigned bytes, FILE *out)
{
    char name[8];

    snprintf(name, sizeof(name), "%s%u", vector_prefix(bytes), reg);

    // A ZMM register on two lines, its upper half first.
    if(bytes == 64)
    {
        fprintf(out, "%-6s", name);
        print_dwords(v->zmm[reg] + 32, 8, out);
        fprintf(out, "\n      ");
        print_dwords(v->zmm[reg], 8, out);
    }
    else
    {
        fprintf(out, "%-6s", name);
        print_dwords(v->zmm[reg], bytes / 4, out);
    }

    fputc('\n', out);
}

static void print_st(const dos64_debug_vectors *v, unsigned i, FILE *out)
{
    const uint8_t *st = v->st[i];

    fprintf(out, "ST%u   %02X%02X %016llX  %.17g", i, st[9], st[8], (unsigned long long)quad(st), vr_extended(st));
}

static void print_all(const dos64_debug_vectors *v, FILE *out)
{
    fprintf(out, "FCW %04X  FSW %04X  FTW %02X  FOP %04X\nFIP %016llX  FDP %016llX\n", v->fcw, v->fsw, v->ftw, v->fop,
            (unsigned long long)v->fip, (unsigned long long)v->fdp);

    for(unsigned i = 0; i < 8; i++)
    {
        print_st(v, i, out);
        fputc('\n', out);
    }

    fprintf(out, "MXCSR %04X\n", (unsigned)v->mxcsr);

    unsigned bytes = vector_bytes(v);

    for(unsigned r = 0; r < vector_count(v); r++) print_vector(v, r, bytes, out);

    if(v->present & DOS64_VECTORS_AVX512)
        for(unsigned i = 0; i < 8; i++)
            fprintf(out, "K%u %016llX%s", i, (unsigned long long)v->k[i], i % 4 == 3 ? "\n" : " ");
}

/** One vector register with its lanes: floats and doubles, the most significant first, as its digits. */
static void print_lanes(const dos64_debug_vectors *v, unsigned reg, unsigned bytes, FILE *out)
{
    print_vector(v, reg, bytes, out);
    fprintf(out, "  float ");

    for(unsigned i = bytes / 4; i-- > 0;)
    {
        float f;

        memcpy(&f, v->zmm[reg] + 4 * i, 4);
        fprintf(out, " %g", (double)f);
    }

    fprintf(out, "\n  double");

    for(unsigned i = bytes / 8; i-- > 0;)
    {
        double d;

        memcpy(&d, v->zmm[reg] + 8 * i, 8);
        fprintf(out, " %g", d);
    }

    fputc('\n', out);
}

/** Splits @p name into its letters, in upper case, and its number: false when it has letters only or more. */
static bool split_name(const char *name, char *letters, size_t size, unsigned *number, bool *numbered)
{
    size_t n = 0;

    while(isalpha((unsigned char)*name) && n + 1 < size) letters[n++] = (char)toupper((unsigned char)*name++);

    letters[n] = '\0';
    *numbered  = isdigit((unsigned char)*name) != 0;

    if(!*numbered) return !*name;

    char         *end;
    unsigned long value = strtoul(name, &end, 10);

    *number = (unsigned)value;
    return !*end && value < 100;
}

bool vr_print(const dos64_debug_vectors *v, const char *name, FILE *out)
{
    if(!name || !*name)
    {
        print_all(v, out);
        return true;
    }

    char     letters[8];
    unsigned number = 0;
    bool     numbered;

    if(!split_name(name, letters, sizeof(letters), &number, &numbered)) return false;

    if(!numbered)
    {
        if(strcmp(letters, "MXCSR")) return false;

        fprintf(out, "MXCSR %04X\n", (unsigned)v->mxcsr);
        return true;
    }

    unsigned bytes = !strcmp(letters, "XMM") ? 16 : !strcmp(letters, "YMM") ? 32 : !strcmp(letters, "ZMM") ? 64 : 0;

    if(bytes)
    {
        // XMM16 to XMM31 and YMM16 to YMM31 are AVX-512's, the low parts of ZMM16 to ZMM31.
        if(number > 31 || (number > 15 && bytes < 64 && !(v->present & DOS64_VECTORS_AVX512))) return false;

        if((bytes == 32 && !(v->present & DOS64_VECTORS_AVX)) || (bytes == 64 && !(v->present & DOS64_VECTORS_AVX512)))
        {
            fprintf(out, "The processor has no %s registers\n", letters);
            return true;
        }

        print_lanes(v, number, bytes, out);
        return true;
    }

    if(!strcmp(letters, "ST") && number < 8)
    {
        print_st(v, number, out);
        fputc('\n', out);
        return true;
    }

    if(!strcmp(letters, "MM") && number < 8)
    {
        fprintf(out, "MM%u   %016llX\n", number, (unsigned long long)mmx(v, number));
        return true;
    }

    if(!strcmp(letters, "K") && number < 8)
    {
        if(!(v->present & DOS64_VECTORS_AVX512))
        {
            fprintf(out, "The processor has no K registers\n");
            return true;
        }

        fprintf(out, "K%u    %016llX\n", number, (unsigned long long)v->k[number]);
        return true;
    }

    return false;
}