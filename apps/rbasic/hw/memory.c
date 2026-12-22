// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file memory.c
 * @brief The hardware model's address space: the BIOS's data, the program's variables and strings in DGROUP and its
 *        arrays' segments, the ROM, PEEK, POKE, DEF SEG, VARPTR, VARSEG, BSAVE and BLOAD (D327).
 *
 * The BIOS's data area starts as QBasic 1.1 found it on a VGA (the bytes measured in SCREEN 0), and the fields that
 * follow the screen, the keyboard and the clock are read from them each time: their values in each mode were
 * measured with QBasic's PEEK after SCREEN, WIDTH, LOCATE and PRINT.
 */

#include <stdlib.h>
#include <string.h>

#include "hw/internal.h"

/** The BIOS's data as QBasic 1.1 found it in SCREEN 0 on a VGA; the fields that change are computed on reading. */
static const struct
{
    uint8_t offset;
    uint8_t value;
} bda_initial[] = {
    {0x00, 0xF8},
    {0x01, 0x03},
    {0x08, 0x78},
    {0x09, 0x03},
    {0x0E, 0xC0},
    {0x0F, 0x9F},
    {0x13, 0x7F},
    {0x14, 0x02},
    {0x63, 0xD4},
    {0x64, 0x03},
    {0x75, 0x01},
    {0x76, 0xC0},
    {0x78, 0x14},
    {0x7C, 0x0A},
    {0x80, 0x1E},
    {0x82, 0x3E},
    {0x87, 0x60},
    {0x88, 0xF9},
    {0x8A, 0x08},
    {0x8F, 0x07},
    {0x96, 0x10},
    {0xA8, 0xC0},
    {0xA9, 0x66},
    {0xAB, 0xC0},
    {0xB9, 0x40},
};

rbhw *rbhw_new(rbs_console *console, rbrt_heap *heap, const rbhw_env *env)
{
    rbhw *hw = calloc(1, sizeof(*hw));
    if(hw == NULL) return NULL;
    hw->ram    = calloc(1, RBHW_MEMORY_SIZE);
    hw->planes = calloc(4, 65536);
    if(hw->ram == NULL || hw->planes == NULL)
    {
        rbhw_free(hw);
        return NULL;
    }
    hw->con  = console;
    hw->heap = heap;
    if(env != NULL) hw->env = *env;
    hw->segment = RBHW_DGROUP;
    for(size_t i = 0; i < sizeof(bda_initial) / sizeof(bda_initial[0]); i++)
        hw->ram[0x400 + bda_initial[i].offset] = bda_initial[i].value;
    /* The vectors of the interrupts the model serves point into its ROM. */
    for(int n = 0; n < 256; n++)
    {
        if(!rbhw_bios_serves(n)) continue;
        uint16_t off       = (uint16_t)(RBHW_ROM_STUBS + n);
        hw->ram[n * 4]     = (uint8_t)off;
        hw->ram[n * 4 + 1] = (uint8_t)(off >> 8);
        hw->ram[n * 4 + 2] = 0x00;
        hw->ram[n * 4 + 3] = 0xF0;
    }
    hw->mode_key = -1;
    hw->port21   = 0xB8;
    for(int i = 0; i < 3; i++)
    {
        hw->pit_mode[i]   = 3;
        hw->pit_reload[i] = 0;
    }
    rbhw_mouse_reset(hw);
    hw->mouse.visible = -1;
    return hw;
}

void rbhw_free(rbhw *hw)
{
    if(hw == NULL) return;
    if(hw->sounding && hw->env.speaker != NULL && hw->env.speaker->silence != NULL)
        hw->env.speaker->silence(hw->env.speaker->ctx);
    free(hw->ram);
    free(hw->planes);
    free(hw->maps);
    free(hw);
}

uint64_t rbhw_now(rbhw *hw)
{
    if(hw->env.microseconds != NULL) return hw->env.microseconds(hw->env.ctx);
    return hw->ticks;
}

int rbhw_mode_key(const rbhw *hw)
{
    const rbs_console *c = hw->con;
    if(c->mode == 0) return -(c->cols * 100 + c->rows);
    return c->mode;
}

uint8_t rbhw_bios_mode(const rbhw *hw)
{
    switch(hw->con->mode)
    {
        case 0:
            return hw->con->cols == 40 ? 0x01 : 0x03;
        case 1:
            return 0x04;
        case 2:
            return 0x06;
        case 7:
            return 0x0D;
        case 8:
            return 0x0E;
        case 9:
            return 0x10;
        case 10:
            return 0x0F;
        case 11:
            return 0x11;
        case 12:
            return 0x12;
        default:
            return 0x13;
    }
}

uint16_t rbhw_equipment(const rbhw *hw)
{
    /* SCREEN 10 is the monochrome adapter's mode: QBasic says so in the equipment word. */
    return hw->con->mode == 10 ? 0x4237 : 0x4227;
}

uint32_t rbhw_bios_ticks(const rbhw *hw)
{
    const rbs_console *c = hw->con;
    if(c->env.clock.now == NULL) return 0;
    rbs_datetime now;
    c->env.clock.now(c->env.clock.ctx, &now);
    uint64_t hundredths =
        ((uint64_t)now.hour * 3600 + (uint64_t)now.minute * 60 + (uint64_t)now.second) * 100 + (uint64_t)now.hundredth;
    return (uint32_t)(hundredths * 1573040u / 8640000u);
}

/** The BIOS's page size of the mode: the text page's, or the one the VGA BIOS gives each graphics mode. */
static uint16_t bios_page_size(const rbhw *hw)
{
    switch(hw->con->mode)
    {
        case 0:
            return (uint16_t)hw->con->page_size;
        case 7:
        case 13:
            return 0x2000;
        case 9:
        case 10:
            return 0x8000;
        case 11:
        case 12:
            return 0xA000;
        default:
            return 0x4000;
    }
}

static bool key_waiting(rbhw *hw, int *key)
{
    int  k       = 0;
    bool waiting = hw->env.key_peek != NULL && hw->env.key_peek(hw->env.ctx, &k);
    if(key != NULL) *key = k;
    return waiting;
}

static uint8_t bda_read(rbhw *hw, unsigned off)
{
    const rbs_console *c    = hw->con;
    int                page = c->mode == 0 ? c->visual_page : (c->gfx != NULL ? c->gfx->visual_page : 0);
    switch(off)
    {
        case 0x10:
            return (uint8_t)rbhw_equipment(hw);
        case 0x11:
            return (uint8_t)(rbhw_equipment(hw) >> 8);
        case 0x17:
        case 0x18:
        {
            unsigned flags = hw->env.shift_flags != NULL ? hw->env.shift_flags(hw->env.ctx) : 0;
            return (uint8_t)(off == 0x17 ? flags : flags >> 8);
        }
        case 0x1A:
            return 0x1E;
        case 0x1C:
            return key_waiting(hw, NULL) ? 0x20 : 0x1E;
        case 0x1B:
        case 0x1D:
            return 0;
        case 0x1E:
        case 0x1F:
        {
            int key;
            if(!key_waiting(hw, &key)) return hw->ram[0x400 + off];
            if(key & RBS_KEY_EXT) return off == 0x1E ? 0 : (uint8_t)key;
            return off == 0x1E ? (uint8_t)key : 0;
        }
        case 0x49:
        case 0xBA:
            return rbhw_bios_mode(hw);
        case 0x4A:
            return (uint8_t)c->cols;
        case 0x4B:
            return 0;
        case 0x4C:
            return (uint8_t)bios_page_size(hw);
        case 0x4D:
            return (uint8_t)(bios_page_size(hw) >> 8);
        case 0x4E:
        case 0x4F:
        {
            uint16_t start = (uint16_t)(bios_page_size(hw) * (unsigned)page);
            return (uint8_t)(off == 0x4E ? start : start >> 8);
        }
        case 0x60:
            if(c->mode != 0) return 0;
            return (uint8_t)c->cursor_stop;
        case 0x61:
            if(c->mode != 0) return 0;
            return (uint8_t)(c->cursor_start | (c->cursor_visible ? 0 : 0x20));
        case 0x62:
            return (uint8_t)page;
        case 0x6C:
        case 0x6D:
        case 0x6E:
        case 0x6F:
            return (uint8_t)(rbhw_bios_ticks(hw) >> ((off - 0x6C) * 8));
        case 0x70:
            return 0;
        case 0x84:
            /* WIDTH 80, 43 has the VGA BIOS's 50 rows of 8 lines. */
            return (uint8_t)(c->mode == 0 && c->rows == 43 ? 49 : c->rows - 1);
        case 0x85:
            if(c->mode == 0) return c->rows == 25 ? 16 : 8;
            return (uint8_t)c->char_height;
        case 0x86:
            return 0;
        case 0x89:
            if(c->mode == 10) return 0x53;
            if(c->mode == 0 && c->rows == 43) return 0x41;
            return 0x51;
        default:
            break;
    }
    if(off >= 0x50 && off < 0x60)
    {
        int p   = (int)(off - 0x50) / 2;
        int row = c->cursor_row[p] - 1, col = c->cursor_col[p] - 1;
        if(col >= c->cols) col = c->cols - 1;
        if(row < 0) row = 0;
        if(col < 0) col = 0;
        return (uint8_t)((off & 1) ? row : col);
    }
    return hw->ram[0x400 + off];
}

static void bda_write(rbhw *hw, unsigned off, uint8_t value)
{
    switch(off)
    {
        case 0x17:
        case 0x18:
        {
            if(hw->env.set_shift_flags == NULL) return;
            unsigned flags = hw->env.shift_flags != NULL ? hw->env.shift_flags(hw->env.ctx) : 0;
            flags          = off == 0x17 ? (flags & 0xFF00u) | value : (flags & 0xFFu) | ((unsigned)value << 8);
            hw->env.set_shift_flags(hw->env.ctx, flags);
            return;
        }
        case 0x1A:
        case 0x1C:
            /* The head set to the tail, or the tail to the head: the buffer is empty. */
            if(value == bda_read(hw, off == 0x1A ? 0x1C : 0x1A) && hw->env.flush_keys != NULL)
                hw->env.flush_keys(hw->env.ctx);
            return;
        default:
            hw->ram[0x400 + off] = value;
            return;
    }
}

/* Mappings */

static uint32_t dgroup_linear(uint16_t off) { return RBHW_DGROUP * 16u + off; }

/** The string space's addresses in DGROUP, from its origin; false when it has none there. */
static bool heap_range(const rbhw *hw, uint32_t *start, uint32_t *end)
{
    const rbrt_heap *h = hw->heap;
    if(h == NULL || h->base == NULL || h->origin >= 0x10000u) return false;
    size_t size = h->size;
    if(size > 0x10000u - h->origin) size = 0x10000u - h->origin;
    *start = dgroup_linear((uint16_t)h->origin);
    *end   = *start + (uint32_t)size;
    return true;
}

static bool overlaps(uint32_t a, uint32_t a_end, uint32_t b, uint32_t b_end) { return a < b_end && b < a_end; }

/** Finds room for @p span bytes from @p low to @p high, aligned to @p align, clear of every mapping and the strings. */
static bool find_room(const rbhw *hw, uint32_t low, uint32_t high, uint32_t span, uint32_t align, uint32_t *at)
{
    uint32_t candidate = low;
    bool     moved     = true;
    while(moved)
    {
        moved = false;
        if(candidate + span > high) return false;
        uint32_t hs, he;
        if(heap_range(hw, &hs, &he) && overlaps(candidate, candidate + span, hs, he))
        {
            candidate = (he + align - 1) / align * align;
            moved     = true;
            continue;
        }
        for(size_t i = 0; i < hw->map_count; i++)
        {
            const rbhw_map *m = &hw->maps[i];
            if(overlaps(candidate, candidate + span, m->linear, m->linear + m->span))
            {
                candidate = (m->linear + m->span + align - 1) / align * align;
                moved     = true;
                break;
            }
        }
    }
    *at = candidate;
    return true;
}

int rbhw_map_block(rbhw *hw, const rbhw_block *block, bool temporary, rbhw_map **out)
{
    if(!temporary)
        for(size_t i = 0; i < hw->map_count; i++)
        {
            rbhw_map *m = &hw->maps[i];
            if(m->host == block->host && !m->temporary && m->kind == block->kind && m->size >= block->size)
            {
                *out = m;
                return RB_OK;
            }
        }
    size_t   size = block->size > 0 ? block->size : 1;
    uint32_t at;
    bool     far = block->far;
    if(!far)
    {
        uint32_t span = (uint32_t)((size + 1) & ~(size_t)1);
        if(size <= 0x10000u - RBHW_DATA_START &&
           find_room(hw, dgroup_linear(RBHW_DATA_START), dgroup_linear(0) + 0x10000u, span, 2, &at))
            goto found;
        far = true; /* DGROUP is full: the variable goes to a segment of its own, as a far array would. */
    }
    {
        uint32_t span = (uint32_t)((size + 15) & ~(size_t)15);
        if(size > RBHW_FAR_END * 16u || !find_room(hw, RBHW_FAR_START * 16u, RBHW_FAR_END * 16u, span, 16, &at))
            return RB_ERR_OUT_OF_MEMORY;
    }
found:
    if(hw->map_count == hw->map_capacity)
    {
        size_t    capacity = hw->map_capacity ? hw->map_capacity * 2 : 32;
        rbhw_map *maps     = realloc(hw->maps, capacity * sizeof(*maps));
        if(maps == NULL) return RB_ERR_OUT_OF_MEMORY;
        hw->maps         = maps;
        hw->map_capacity = capacity;
    }
    rbhw_map *m  = &hw->maps[hw->map_count++];
    m->host      = block->host;
    m->size      = block->size;
    m->kind      = block->kind;
    m->linear    = at;
    m->far       = far;
    m->span      = far ? (uint32_t)((size + 15) & ~(size_t)15) : (uint32_t)((size + 1) & ~(size_t)1);
    m->temporary = temporary;
    *out         = m;
    return RB_OK;
}

int rbhw_varptr(rbhw *hw, const rbhw_block *block, size_t offset, uint16_t *segment, uint16_t *pointer)
{
    rbhw_map *m;
    int       err = rbhw_map_block(hw, block, false, &m);
    if(err) return err;
    if(!m->far)
    {
        *segment = RBHW_DGROUP;
        *pointer = (uint16_t)(m->linear - dgroup_linear(0) + offset);
        return RB_OK;
    }
    /* An array's segment is its own; beyond 64 KB its elements are reached by the segment after. */
    uint32_t base = m->linear / 16;
    if(offset <= 0xFFFFu)
    {
        *segment = (uint16_t)base;
        *pointer = (uint16_t)offset;
    }
    else
    {
        *segment = (uint16_t)(base + offset / 16);
        *pointer = (uint16_t)(offset % 16);
    }
    return RB_OK;
}

static void remove_map(rbhw *hw, size_t i)
{
    hw->maps[i]  = hw->maps[--hw->map_count];
    hw->last_map = 0;
}

void rbhw_release(rbhw *hw, const void *host)
{
    for(size_t i = hw->map_count; i-- > 0;)
        if(hw->maps[i].host == host) remove_map(hw, i);
}

void rbhw_release_range(rbhw *hw, const void *low, const void *high)
{
    for(size_t i = hw->map_count; i-- > 0;)
    {
        const uint8_t *h = hw->maps[i].host;
        if(h >= (const uint8_t *)low && h < (const uint8_t *)high) remove_map(hw, i);
    }
}

void rbhw_release_temporary(rbhw *hw)
{
    for(size_t i = hw->map_count; i-- > 0;)
        if(hw->maps[i].temporary) remove_map(hw, i);
}

static rbhw_map *find_map(rbhw *hw, uint32_t linear)
{
    if(hw->last_map < hw->map_count)
    {
        rbhw_map *m = &hw->maps[hw->last_map];
        if(linear >= m->linear && linear < m->linear + m->span) return m;
    }
    for(size_t i = 0; i < hw->map_count; i++)
    {
        rbhw_map *m = &hw->maps[i];
        if(linear >= m->linear && linear < m->linear + m->span)
        {
            hw->last_map = i;
            return m;
        }
    }
    return NULL;
}

static uint8_t map_read(rbhw *hw, const rbhw_map *m, uint32_t off)
{
    if(off >= m->size) return 0;
    if(m->kind == RBHW_BYTES) return ((const uint8_t *)m->host)[off];
    const rbrt_str *s = (const rbrt_str *)m->host + off / 4;
    uint32_t        v = (off % 4) < 2 ? s->len : (s->len ? rbrt_sadd(hw->heap, s) & 0xFFFFu : 0);
    return (uint8_t)((off % 2) ? v >> 8 : v);
}

static void map_write(rbhw *hw, const rbhw_map *m, uint32_t off, uint8_t value)
{
    if(off >= m->size) return;
    if(m->kind == RBHW_BYTES)
    {
        ((uint8_t *)m->host)[off] = value;
        return;
    }
    /*
     * A descriptor's length may change within its block's characters, as QBasic's POKE does, and FRE("") then finds the
     * string space corrupt until it is put back. A length past the block, or another address, cannot be shown: the
     * descriptor keeps its own and the string space is corrupt from then on (D339).
     */
    rbrt_str *s = (rbrt_str *)m->host + off / 4;
    if(off % 4 >= 2)
    {
        if(map_read(hw, m, off) != value) hw->strings_poked = true;
        return;
    }
    uint16_t len = (off % 4) == 0 ? (uint16_t)((s->len & 0xFF00u) | value)
                                  : (uint16_t)((s->len & 0x00FFu) | ((unsigned)value << 8));
    if(s->data != NULL && len > 0 && len <= rbrt_str_room(hw->heap, s))
        s->len = len;
    else if(len != s->len)
        hw->strings_poked = true;
}

/* The address space */

static bool rom_byte(uint32_t linear, uint8_t *value)
{
    if(linear == 0xFFFFE)
    {
        *value = 0xFC; /* An AT's model byte. */
        return true;
    }
    uint32_t stub = linear - (0xF0000u + RBHW_ROM_STUBS);
    if(linear >= 0xF0000u + RBHW_ROM_STUBS && stub < 256 && rbhw_bios_serves((int)stub))
    {
        *value = 0xCF; /* IRET */
        return true;
    }
    *value = 0xFF;
    return true;
}

uint8_t rbhw_read(rbhw *hw, uint32_t linear)
{
    linear %= RBHW_MEMORY_SIZE;
    if(linear < 0x400) return hw->ram[linear];
    if(linear < 0x500) return bda_read(hw, linear - 0x400);
    if(linear >= 0xA0000 && linear < 0xC0000)
    {
        uint8_t v;
        return rbhw_video_read(hw, linear, &v) ? v : 0xFF;
    }
    if(linear >= 0xC0000 && linear < 0xF0000) return 0xFF;
    if(linear >= 0xF0000 && linear < 0x100000)
    {
        uint8_t v;
        rom_byte(linear, &v);
        return v;
    }
    rbhw_map *m = find_map(hw, linear);
    if(m != NULL) return map_read(hw, m, linear - m->linear);
    uint32_t hs, he;
    if(heap_range(hw, &hs, &he) && linear >= hs && linear < he) return hw->heap->base[linear - hs];
    return hw->ram[linear];
}

void rbhw_write(rbhw *hw, uint32_t linear, uint8_t value)
{
    linear %= RBHW_MEMORY_SIZE;
    if(linear < 0x400)
    {
        hw->ram[linear] = value;
        return;
    }
    if(linear < 0x500)
    {
        bda_write(hw, linear - 0x400, value);
        return;
    }
    if(linear >= 0xA0000 && linear < 0xC0000)
    {
        rbhw_video_write(hw, linear, value);
        return;
    }
    if(linear >= 0xC0000 && linear < 0x100000) return;
    rbhw_map *m = find_map(hw, linear);
    if(m != NULL)
    {
        map_write(hw, m, linear - m->linear, value);
        return;
    }
    uint32_t hs, he;
    if(heap_range(hw, &hs, &he) && linear >= hs && linear < he)
    {
        // The bytes the string space keeps before each string stand for QBasic's back pointer: a POKE corrupts it
        if(rbrt_heap_header(hw->heap, linear - hs))
            hw->strings_poked = true;
        else
            hw->heap->base[linear - hs] = value;
        return;
    }
    hw->ram[linear] = value;
}

bool rbhw_strings_corrupt(const rbhw *hw)
{ return hw != NULL && (hw->strings_poked || (hw->heap != NULL && !rbrt_heap_intact(hw->heap))); }

/* PEEK, POKE and DEF SEG */

static bool word_range(long v) { return v >= -32768 && v <= 65535; }

int rbhw_def_seg(rbhw *hw, bool has_segment, long segment)
{
    if(!has_segment)
    {
        hw->segment = RBHW_DGROUP;
        return RB_OK;
    }
    if(!word_range(segment)) return RB_ERR_OVERFLOW;
    hw->segment = (uint16_t)segment;
    return RB_OK;
}

uint16_t rbhw_segment(const rbhw *hw) { return hw->segment; }

static uint32_t address(const rbhw *hw, uint16_t offset) { return (uint32_t)hw->segment * 16u + offset; }

int rbhw_peek(rbhw *hw, long offset, rb_integer *out)
{
    if(!word_range(offset)) return RB_ERR_OVERFLOW;
    *out = rbhw_read(hw, address(hw, (uint16_t)offset));
    return RB_OK;
}

int rbhw_poke(rbhw *hw, long offset, long value)
{
    if(!word_range(offset) || !word_range(value)) return RB_ERR_OVERFLOW;
    rbhw_write(hw, address(hw, (uint16_t)offset), (uint8_t)value);
    return RB_OK;
}

/* BSAVE and BLOAD */

int rbhw_bsave(rbhw *hw, const rbio_host *host, void *ctx, const char *path, long offset, long length)
{
    if(!word_range(offset) || !word_range(length)) return RB_ERR_OVERFLOW;
    if(host == NULL || host->open == NULL) return RB_ERR_ADVANCED_FEATURE;
    uint16_t off = (uint16_t)offset, len = (uint16_t)length;
    uint8_t *data = malloc(7u + len);
    if(data == NULL) return RB_ERR_OUT_OF_MEMORY;
    data[0] = 0xFD;
    data[1] = (uint8_t)hw->segment;
    data[2] = (uint8_t)(hw->segment >> 8);
    data[3] = (uint8_t)off;
    data[4] = (uint8_t)(off >> 8);
    data[5] = (uint8_t)len;
    data[6] = (uint8_t)(len >> 8);
    for(uint32_t i = 0; i < len; i++) data[7 + i] = rbhw_read(hw, address(hw, (uint16_t)(off + i)));
    void *handle;
    int   err = host->open(ctx, path, RBIO_ACCESS_WRITE, RBIO_CREATE, RBIO_SHARE_COMPAT, &handle);
    if(!err)
    {
        err      = host->write(ctx, handle, 0, data, 7u + len);
        int cerr = host->close(ctx, handle);
        if(!err) err = cerr;
    }
    free(data);
    return err;
}

int rbhw_bload(rbhw *hw, const rbio_host *host, void *ctx, const char *path, bool has_offset, long offset)
{
    if(has_offset && !word_range(offset)) return RB_ERR_OVERFLOW;
    if(host == NULL || host->open == NULL) return RB_ERR_ADVANCED_FEATURE;
    void *handle;
    int   err = host->open(ctx, path, RBIO_ACCESS_READ, RBIO_OPEN_EXISTING, RBIO_SHARE_COMPAT, &handle);
    if(err) return err;
    uint8_t  header[7] = {0};
    size_t   got       = 0;
    uint8_t *data      = NULL;
    err                = host->read(ctx, handle, 0, header, sizeof(header), &got);
    if(!err && (got < sizeof(header) || header[0] != 0xFD)) err = RB_ERR_BAD_FILE_MODE;
    uint16_t len = (uint16_t)(header[5] | header[6] << 8);
    if(!err)
    {
        data = malloc(len ? len : 1);
        if(data == NULL) err = RB_ERR_OUT_OF_MEMORY;
    }
    if(!err) err = host->read(ctx, handle, sizeof(header), data, len, &got);
    int cerr = host->close(ctx, handle);
    if(!err) err = cerr;
    if(!err)
    {
        uint16_t seg = has_offset ? hw->segment : (uint16_t)(header[1] | header[2] << 8);
        uint16_t off = has_offset ? (uint16_t)offset : (uint16_t)(header[3] | header[4] << 8);
        for(size_t i = 0; i < got; i++) rbhw_write(hw, (uint32_t)seg * 16u + (uint16_t)(off + i), data[i]);
    }
    free(data);
    return err;
}