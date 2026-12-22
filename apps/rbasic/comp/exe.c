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
 * @file exe.c
 * @brief Make EXE File: RBRT.EXE's PE32+ image with the program's section added after its last (D331).
 *
 * The section goes after every section of the runtime, in the image's address space and in the file, so that nothing
 * of the runtime moves and none of its relocations change: its header is added to the section table, which has room
 * before the first section's data, and the image's size, the number of sections, the size of its code and the
 * checksum are set. Its characteristics make it code that the loader maps executable and read-only.
 */

#include "comp/comp.h"
#include "comp/crt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void set16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void set32(uint8_t *p, uint32_t v)
{
    for(int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static uint32_t align_up(uint32_t v, uint32_t a) { return a ? (v + a - 1) / a * a : v; }

/** The PE checksum: the file's 16-bit words summed with their carries, the checksum's own field as 0, plus its size. */
static uint32_t checksum(const uint8_t *p, size_t len, size_t field)
{
    uint64_t sum = 0;
    for(size_t i = 0; i < len; i += 2)
    {
        if(i == field || i == field + 2) continue;
        uint32_t w = p[i] | (i + 1 < len ? p[i + 1] << 8 : 0);
        sum += w;
        sum = (sum & 0xFFFF) + (sum >> 16);
    }
    sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint32_t)sum + (uint32_t)len;
}

#define SECTION_HEADER 40
#define SCN_CODE       0x00000020u
#define SCN_EXECUTE    0x20000000u
#define SCN_READ       0x40000000u

bool rbx_make_exe(const uint8_t *rt, size_t rt_size, const uint8_t *section, size_t size, uint8_t **exe,
                  size_t *exe_size)
{
    if(rt_size < 0x40 || rt[0] != 'M' || rt[1] != 'Z' || size > 0x40000000u) return false;
    uint32_t pe = get32(rt + 0x3C);
    if(pe > rt_size - 24 || memcmp(rt + pe, "PE\0\0", 4)) return false;
    const uint8_t *coff = rt + pe + 4;
    uint16_t       nsec = get16(coff + 2), optsize = get16(coff + 16);
    uint32_t       opt = pe + 24;
    if(get16(coff) != 0x8664 || optsize < 112 || opt + optsize > rt_size || get16(rt + opt) != 0x20B) return false;
    uint32_t salign = get32(rt + opt + 32), falign = get32(rt + opt + 36), headers = get32(rt + opt + 60);
    uint32_t table = opt + optsize, end_va = 0, first_raw = UINT32_MAX;
    if(table + (uint32_t)(nsec + 1) * SECTION_HEADER > rt_size) return false;
    for(uint16_t i = 0; i < nsec; i++)
    {
        const uint8_t *s = rt + table + (size_t)i * SECTION_HEADER;
        // A runtime that holds a program already is not one to add to
        if(!memcmp(s, RBX_SECTION, sizeof RBX_SECTION)) return false;
        uint32_t vs = get32(s + 8), va = get32(s + 12), rs = get32(s + 16), raw = get32(s + 20);
        if(va + align_up(vs ? vs : rs, salign) > end_va) end_va = va + align_up(vs ? vs : rs, salign);
        if(rs && raw < first_raw) first_raw = raw;
    }
    // Room for one more section header, which must be zeros now
    uint32_t at = table + (uint32_t)nsec * SECTION_HEADER;
    if(at + SECTION_HEADER > headers || at + SECTION_HEADER > first_raw) return false;
    for(uint32_t i = 0; i < SECTION_HEADER; i++)
        if(rt[at + i]) return false;

    uint32_t raw   = align_up((uint32_t)rt_size, falign);
    uint32_t rsize = align_up((uint32_t)size, falign);
    uint32_t va    = align_up(end_va, salign);
    size_t   total = (size_t)raw + rsize;
    uint8_t *out   = calloc(1, total);
    if(!out) return false;
    memcpy(out, rt, rt_size);
    memcpy(out + raw, section, size);
    uint8_t *s = out + at;
    memcpy(s, RBX_SECTION, sizeof RBX_SECTION);
    set32(s + 8, (uint32_t)size);
    set32(s + 12, va);
    set32(s + 16, rsize);
    set32(s + 20, raw);
    set32(s + 36, SCN_CODE | SCN_EXECUTE | SCN_READ);
    set16(out + pe + 4 + 2, (uint16_t)(nsec + 1));
    set32(out + opt + 4, get32(out + opt + 4) + rsize);            // SizeOfCode
    set32(out + opt + 56, align_up(va + (uint32_t)size, salign));  // SizeOfImage
    set32(out + opt + 64, checksum(out, total, opt + 64));
    *exe      = out;
    *exe_size = total;
    return true;
}

/* ---- From files ------------------------------------------------------------------------------------------------- */

static uint8_t *read_all(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if(!f) return NULL;
    uint8_t *buf = NULL;
    size_t   n = 0, cap = 0;
    for(;;)
    {
        if(n == cap)
        {
            uint8_t *more = realloc(buf, cap = cap ? cap * 2 : 1 << 20);
            if(!more)
            {
                free(buf);
                fclose(f);
                return NULL;
            }
            buf = more;
        }
        size_t got = fread(buf + n, 1, cap - n, f);
        if(!got) break;
        n += got;
    }
    fclose(f);
    *len = n;
    return buf;
}

rbx_result rbx_make_exe_file(const rbir_program *ir, const rbf_program *src, const char *name,
                             const rbx_options *options, const char *runtime_path, const char *exe_path)
{
    size_t   rt_size = 0;
    uint8_t *rt      = read_all(runtime_path, &rt_size);
    if(!rt) return RBX_NO_RUNTIME;
    uint8_t *section = NULL, *exe = NULL;
    size_t   size = 0, exe_size = 0;
    if(!rbx_compile(ir, src, name, options, &section, &size))
    {
        free(rt);
        return RBX_NO_MEMORY;
    }
    bool made = rbx_make_exe(rt, rt_size, section, size, &exe, &exe_size);
    free(rt);
    free(section);
    if(!made) return RBX_BAD_RUNTIME;
    FILE *f  = fopen(exe_path, "wb");
    bool  ok = f && fwrite(exe, 1, exe_size, f) == exe_size;
    if(f && fclose(f)) ok = false;
    free(exe);
    if(!ok)
    {
        remove(exe_path);
        return RBX_CANNOT_WRITE;
    }
    return RBX_MADE;
}

const char *rbx_result_text(rbx_result result)
{
    switch(result)
    {
        case RBX_MADE:
            return "";
        case RBX_NO_MEMORY:
            return "Out of memory";
        case RBX_NO_RUNTIME:
            return "RBASIC's runtime, RBRT.EXE, cannot be read";
        case RBX_BAD_RUNTIME:
            return "RBRT.EXE is not RBASIC's runtime";
        default:
            return "The program cannot be written";
    }
}