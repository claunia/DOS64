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
 * @file vga.c
 * @brief The hardware model's VGA: the video memory over the console's and the graphics part's pages, and the
 *        registers, DAC and retrace a program reaches through its ports (D327).
 *
 * The pages stay the graphics part's surfaces of attributes; the model turns them into what a VGA's memory holds when
 * a program reads it, and back when it writes. In the 16-colour modes a byte at A000h is eight pixels in each of four
 * planes, read through the latches as the read map or the colour compare give it and written through the map mask,
 * set/reset, the rotation, the logical function and the bit mask, in each of the four write modes. SCREEN 10 keeps an
 * attribute's two bits in planes 0 and 1 and in planes 2 and 3, and SCREEN 11 its one bit in every plane, as QBasic
 * writes them; their pixels are read back from planes 0 and 2, and from plane 0, which is what QBasic's POINT showed
 * after the measuring program wrote planes of its own. Bytes no page holds are kept in planes of their own.
 *
 * The registers start as QBasic 1.1 left them in each mode, read on a VGA with INP after SCREEN and WIDTH.
 */

#include <string.h>

#include "graphics/gfx.h"
#include "hw/internal.h"

/** The registers QBasic leaves in a mode: the sequencer's, the graphics controller's, the CRTC's, the attributes'. */
typedef struct
{
    uint8_t seq[5];
    uint8_t gc[9];
    uint8_t crtc[25];
    uint8_t ac[21];
    uint8_t misc;
} vga_regs;

/* SCREEN 0 in 80 by 25, in 40 by 25, in 43 or 50 rows; SCREEN 1, 2, 7, 8, 9, 10, 11, 12 and 13. */
static const vga_regs mode_regs[] = {
    {{0x03, 0x00, 0x03, 0x00, 0x02},
     {0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x0F, 0xFF},
     {0x5F, 0x4F, 0x50, 0x82, 0x55, 0x81, 0xBF, 0x1F, 0x00, 0x4F, 0x27, 0x07, 0x00,
     0x00, 0x00, 0xA4, 0x9C, 0x8E, 0x8F, 0x28, 0x1F, 0x96, 0xB9, 0xA3, 0xFF},
     {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x14, 0x07, 0x38, 0x39, 0x3A,
     0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x0C, 0x00, 0x0F, 0x08, 0x00},
     0x67},
    {{0x03, 0x08, 0x03, 0x00, 0x02},
     {0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x0F, 0xFF},
     {0x2D, 0x27, 0x28, 0x90, 0x2B, 0xA0, 0xBF, 0x1F, 0x00, 0x4F, 0x27, 0x07, 0x00,
     0x00, 0x00, 0x2A, 0x9C, 0x8E, 0x8F, 0x14, 0x1F, 0x96, 0xB9, 0xA3, 0xFF},
     {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x14, 0x07, 0x38, 0x39, 0x3A,
     0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x0C, 0x00, 0x0F, 0x08, 0x00},
     0x67},
    {{0x03, 0x00, 0x03, 0x00, 0x02},
     {0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x0E, 0x0F, 0xFF},
     {0x5F, 0x4F, 0x50, 0x82, 0x55, 0x81, 0xBF, 0x1F, 0x00, 0x47, 0x27, 0x07, 0x00,
     0x00, 0x00, 0xF5, 0x9C, 0x8E, 0x8F, 0x28, 0x1F, 0x96, 0xB9, 0xA3, 0xFF},
     {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x14, 0x07, 0x38, 0x39, 0x3A,
     0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x0C, 0x00, 0x0F, 0x08, 0x00},
     0x67},
    {{0x03, 0x09, 0x03, 0x00, 0x02},
     {0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x0F, 0x0F, 0xFF},
     {0x2D, 0x27, 0x28, 0x90, 0x2B, 0x80, 0xBF, 0x1F, 0x00, 0xC1, 0x00, 0x00, 0x00,
     0x00, 0x00, 0x55, 0x9C, 0x8E, 0x8F, 0x14, 0x00, 0x96, 0xB9, 0xA2, 0xFF},
     {0x00, 0x3B, 0x3D, 0x3F, 0x00, 0x3F, 0x36, 0x06, 0x14, 0x27, 0x1E,
     0x34, 0x1B, 0x36, 0x06, 0x15, 0x01, 0x00, 0x03, 0x00, 0x00},
     0x63},
    {{0x03, 0x01, 0x01, 0x00, 0x06},
     {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0D, 0x0F, 0xFF},
     {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0x00, 0xC1, 0x00, 0x00, 0x00,
     0x00, 0x00, 0xA5, 0x9C, 0x8E, 0x8F, 0x28, 0x00, 0x96, 0xB9, 0xC2, 0xFF},
     {0x00, 0x3F, 0x36, 0x06, 0x14, 0x27, 0x1E, 0x34, 0x1B, 0x36, 0x06,
     0x15, 0x27, 0x16, 0x34, 0x14, 0x01, 0x00, 0x01, 0x00, 0x00},
     0x63},
    {{0x03, 0x09, 0x0F, 0x00, 0x06},
     {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x0F, 0xFF},
     {0x2D, 0x27, 0x28, 0x90, 0x2B, 0x80, 0xBF, 0x1F, 0x00, 0xC0, 0x00, 0x00, 0x00,
     0x00, 0x00, 0x55, 0x9C, 0x8E, 0x8F, 0x14, 0x00, 0x96, 0xB9, 0xE3, 0xFF},
     {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x10, 0x11, 0x12,
     0x13, 0x14, 0x15, 0x16, 0x17, 0x01, 0x00, 0x0F, 0x00, 0x00},
     0x63},
    {{0x03, 0x01, 0x0F, 0x00, 0x06},
     {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x0F, 0xFF},
     {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0x00, 0xC0, 0x00, 0x00, 0x00,
     0x00, 0x00, 0xA5, 0x9C, 0x8E, 0x8F, 0x28, 0x00, 0x96, 0xB9, 0xE3, 0xFF},
     {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x10, 0x11, 0x12,
     0x13, 0x14, 0x15, 0x16, 0x17, 0x01, 0x00, 0x0F, 0x00, 0x00},
     0x63},
    {{0x03, 0x01, 0x0F, 0x00, 0x06},
     {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x0F, 0xFF},
     {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0x00, 0x40, 0x00, 0x00, 0x00,
     0x00, 0x00, 0xA5, 0x83, 0x85, 0x5D, 0x28, 0x0F, 0x63, 0xBA, 0xE3, 0xFF},
     {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x14, 0x07, 0x38, 0x39, 0x3A,
     0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x01, 0x00, 0x0F, 0x00, 0x00},
     0xA3},
    {{0x03, 0x01, 0x0F, 0x00, 0x06},
     {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x0F, 0xFF},
     {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0x00, 0x40, 0x00, 0x00, 0x00,
     0x00, 0x00, 0xA5, 0x83, 0x85, 0x5D, 0x28, 0x0F, 0x63, 0xBA, 0xE3, 0xFF},
     {0x00, 0x08, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x08, 0x00,
     0x00, 0x00, 0x18, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00},
     0xA3},
    {{0x03, 0x01, 0x0F, 0x00, 0x06},
     {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x0F, 0xFF},
     {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0x0B, 0x3E, 0x00, 0x40, 0x00, 0x00, 0x00,
     0x00, 0x00, 0xA5, 0xEA, 0x8C, 0xDF, 0x28, 0x00, 0xE7, 0x04, 0xE3, 0xFF},
     {0x00, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F,
     0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x01, 0x00, 0x0F, 0x00, 0x00},
     0xE3},
    {{0x03, 0x01, 0x0F, 0x00, 0x06},
     {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x0F, 0xFF},
     {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0x0B, 0x3E, 0x00, 0x40, 0x00, 0x00, 0x00,
     0x00, 0x00, 0xA5, 0xEA, 0x8C, 0xDF, 0x28, 0x00, 0xE7, 0x04, 0xE3, 0xFF},
     {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A,
     0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x01, 0x10, 0x0F, 0x00, 0x00},
     0xE3},
    {{0x03, 0x01, 0x0F, 0x00, 0x0E},
     {0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x05, 0x0F, 0xFF},
     {0x5F, 0x4F, 0x50, 0x82, 0x54, 0x80, 0xBF, 0x1F, 0x00, 0x41, 0x00, 0x00, 0x00,
     0x00, 0x00, 0x55, 0x9C, 0x8E, 0x8F, 0x28, 0x40, 0x96, 0xB9, 0xA3, 0xFF},
     {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A,
     0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x41, 0x00, 0x0F, 0x00, 0x00},
     0x63},
};

/** The 16 colours of the 200-line modes' DAC, a component 0 to 63, as the VGA BIOS loads them. */
static const uint8_t cga_dac[16][3] = {
    {0x00, 0x00, 0x00},
    {0x00, 0x00, 0x2A},
    {0x00, 0x2A, 0x00},
    {0x00, 0x2A, 0x2A},
    {0x2A, 0x00, 0x00},
    {0x2A, 0x00, 0x2A},
    {0x2A, 0x15, 0x00},
    {0x2A, 0x2A, 0x2A},
    {0x15, 0x15, 0x15},
    {0x15, 0x15, 0x3F},
    {0x15, 0x3F, 0x15},
    {0x15, 0x3F, 0x3F},
    {0x3F, 0x15, 0x15},
    {0x3F, 0x15, 0x3F},
    {0x3F, 0x3F, 0x15},
    {0x3F, 0x3F, 0x3F},
};

static const vga_regs *regs_of(const rbs_console *c)
{
    switch(c->mode)
    {
        case 0:
            if(c->cols == 40) return &mode_regs[1];
            return c->rows == 25 ? &mode_regs[0] : &mode_regs[2];
        case 1:
            return &mode_regs[3];
        case 2:
            return &mode_regs[4];
        case 7:
            return &mode_regs[5];
        case 8:
            return &mode_regs[6];
        case 9:
            return &mode_regs[7];
        case 10:
            return &mode_regs[8];
        case 11:
            return &mode_regs[9];
        case 12:
            return &mode_regs[10];
        default:
            return &mode_regs[11];
    }
}

static const rbg_mode *gfx_mode(const rbhw *hw)
{
    const rbs_console *c = hw->con;
    return c->mode != 0 && c->gfx != NULL ? c->gfx->mode : NULL;
}

/**
 * A CGA colour (0 to 15) as the attribute controller holds it in the 200-line modes: the bright colours from 10h in
 * SCREEN 7 and 8, from 38h in SCREEN 1 and 2, as QBasic sets them.
 */
static uint8_t cga_ac(int mode, int32_t c)
{
    if(!(c & 8)) return (uint8_t)(c & 7);
    return (uint8_t)((mode == 1 || mode == 2 ? 0x38 : 0x10) | (c & 7));
}

/** Gives the DAC and the attribute controller a colour the graphics part's palette took. */
static void apply_palette(rbhw *hw, const rbg_mode *m, int a, int32_t v)
{
    switch(m->colors)
    {
        case RBG_COLORS_VGA:
        {
            int idx         = m->number == 13 ? a : (hw->ac[a & 15] & 0x3F);
            hw->dac[idx][0] = (uint8_t)(v & 0x3F);
            hw->dac[idx][1] = (uint8_t)((v >> 8) & 0x3F);
            hw->dac[idx][2] = (uint8_t)((v >> 16) & 0x3F);
            break;
        }
        case RBG_COLORS_EGA:
            if(a < 16) hw->ac[a] = (uint8_t)(v & 0x3F);
            break;
        case RBG_COLORS_CGA:
            if(a < 16) hw->ac[a] = cga_ac(m->number, v);
            if(a == 0 && m->number == 1) hw->ac[0x11] = cga_ac(1, v); /* SCREEN 1's background is the border too. */
            break;
        default:
            break;
    }
}

void rbhw_vga_sync(rbhw *hw)
{
    const rbs_console *c   = hw->con;
    const rbg_mode    *m   = gfx_mode(hw);
    int                key = rbhw_mode_key(hw);
    if(key != hw->mode_key)
    {
        const vga_regs *r = regs_of(c);
        memcpy(hw->seq, r->seq, sizeof(hw->seq));
        memcpy(hw->gc, r->gc, sizeof(hw->gc));
        memcpy(hw->crtc, r->crtc, sizeof(hw->crtc));
        memcpy(hw->ac, r->ac, sizeof(hw->ac));
        hw->misc       = r->misc;
        hw->mode_key   = key;
        hw->programmed = false;
        hw->pel_mask   = 0xFF;
        hw->ac_data    = false;
        memset(hw->latch, 0, sizeof(hw->latch));
        memset(hw->dac, 0, sizeof(hw->dac));
        memset(hw->planes, 0, 4 * 65536);
        bool cga = c->mode == 1 || c->mode == 2 || c->mode == 7 || c->mode == 8;
        for(int i = 0; i < 64; i++)
        {
            if(cga)
                memcpy(hw->dac[i], cga_dac[(i & 7) | ((i & 0x10) >> 1)], 3);
            else if(c->mode == 10)
            {
                /* The monochrome levels: off, normal, normal, bright, by bits 3 and 4. */
                static const uint8_t levels[4] = {0x00, 0x2A, 0x2A, 0x3F};
                memset(hw->dac[i], levels[(i >> 3) & 3], 3);
            }
            else if((c->mode == 11 || c->mode == 12) && i < 16)
                memcpy(hw->dac[i], cga_dac[i], 3); /* QBasic loads the 16 colours first, and black after them. */
            else if((c->mode == 11 || c->mode == 12) && i == 16)
                memset(hw->dac[i], 0, 3);
            else
            {
                /* The EGA's 64 colours: rgbRGB, a primary bit two thirds of a component, a secondary one a third. */
                hw->dac[i][0] = (uint8_t)((i & 4 ? 0x2A : 0) + (i & 32 ? 0x15 : 0));
                hw->dac[i][1] = (uint8_t)((i & 2 ? 0x2A : 0) + (i & 16 ? 0x15 : 0));
                hw->dac[i][2] = (uint8_t)((i & 1 ? 0x2A : 0) + (i & 8 ? 0x15 : 0));
            }
        }
        for(int i = 0; i < 256; i++) hw->palette_seen[i] = INT32_MIN;
    }
    if(m == NULL) return;
    for(int a = 0; a < m->attributes; a++)
    {
        int32_t v = c->gfx->palette[a];
        if(v == hw->palette_seen[a]) continue;
        hw->palette_seen[a] = v;
        apply_palette(hw, m, a, v);
    }
}

void rbhw_dac_set(rbhw *hw, int index, uint8_t r, uint8_t g, uint8_t b)
{
    rbhw_vga_sync(hw);
    hw->dac[index & 255][0] = r & 0x3F;
    hw->dac[index & 255][1] = g & 0x3F;
    hw->dac[index & 255][2] = b & 0x3F;
    hw->programmed          = true;
}

void rbhw_ac_set(rbhw *hw, int index, uint8_t value)
{
    rbhw_vga_sync(hw);
    if(index < 0 || index >= (int)sizeof(hw->ac)) return;
    hw->ac[index]  = index < 16 ? (uint8_t)(value & 0x3F) : value;
    hw->programmed = true;
}

static uint32_t level8(uint8_t v) { return ((uint32_t)v * 255 + 31) / 63; }

uint32_t rbhw_rgb(rbhw *hw, int attribute, bool blink)
{
    rbhw_vga_sync(hw);
    const rbg_mode *m = gfx_mode(hw);
    if(m != NULL && !hw->programmed) return rbg_rgb(hw->con->gfx, attribute, blink);
    int idx;
    if(m != NULL && m->number == 13)
        idx = attribute & 255;
    else
        idx = (hw->ac[attribute & 15] & 0x3F) | ((hw->ac[0x14] & 0x0C) << 4);
    const uint8_t *d = hw->dac[idx];
    return level8(d[0]) << 16 | level8(d[1]) << 8 | level8(d[2]);
}

bool rbhw_blink(rbhw *hw)
{
    rbhw_vga_sync(hw);
    return (hw->ac[0x10] & 0x08) != 0;
}

void rbhw_graphics_used(rbhw *hw)
{
    rbhw_vga_sync(hw);
    int mode = hw->con->mode;
    if(mode < 7 || mode > 12 || mode == 11) return;
    hw->gc[1]  = 0;
    hw->gc[3]  = 0;
    hw->gc[5]  = 0;
    hw->gc[8]  = 0xFF;
    hw->seq[2] = 0x0F;
}

/* Video memory */

/** The bytes of A000h a page takes in a 16-colour mode. */
static uint32_t planar_page_bytes(int mode)
{
    switch(mode)
    {
        case 7:
            return 0x2000;
        case 8:
            return 0x4000;
        case 9:
        case 10:
            return 0x8000;
        default:
            return 0x10000;
    }
}

/** The planes' bits of a pixel's attribute, as QBasic writes them. */
static unsigned to_planes(int mode, unsigned a)
{
    if(mode == 10) return (a & 1 ? 3u : 0u) | (a & 2 ? 12u : 0u);
    if(mode == 11) return a & 1 ? 15u : 0u;
    return a & 15;
}

/** The attribute of a pixel's planes, as QBasic's POINT reads them. */
static uint8_t from_planes(int mode, unsigned v)
{
    if(mode == 10) return (uint8_t)((v & 1) | ((v >> 1) & 2));
    if(mode == 11) return (uint8_t)(v & 1);
    return (uint8_t)(v & 15);
}

/** The 8 pixels a byte of A000h holds in a page, or NULL when no page holds it. */
static uint8_t *planar_pixels(rbhw *hw, uint32_t off)
{
    const rbg_screen *s    = hw->con->gfx;
    const rbg_mode   *m    = s->mode;
    uint32_t          pb   = planar_page_bytes(m->number);
    uint32_t          page = off / pb, within = off % pb, bpl = (uint32_t)m->width / 8;
    uint32_t          y = within / bpl, xb = within % bpl;
    if((int)page >= m->pages || y >= (uint32_t)m->height || s->page[page] == NULL) return NULL;
    return s->page[page] + y * (uint32_t)m->width + xb * 8;
}

static void planar_load(rbhw *hw, uint32_t off, uint8_t planes[4])
{
    const uint8_t *px   = planar_pixels(hw, off);
    int            mode = hw->con->mode;
    for(int p = 0; p < 4; p++) planes[p] = hw->planes[(uint32_t)p * 65536u + off];
    if(px == NULL) return;
    /* The planes as last written, for each pixel still showing what they make; a pixel drawn since, as QBasic draws. */
    uint8_t shadow[4];
    memcpy(shadow, planes, 4);
    memset(planes, 0, 4);
    for(int i = 0; i < 8; i++)
    {
        unsigned v = 0;
        for(int p = 0; p < 4; p++)
            if(shadow[p] & (0x80 >> i)) v |= 1u << p;
        if(from_planes(mode, v) != px[i]) v = to_planes(mode, px[i]);
        for(int p = 0; p < 4; p++)
            if(v & (1u << p)) planes[p] |= (uint8_t)(0x80 >> i);
    }
}

static void planar_store(rbhw *hw, uint32_t off, const uint8_t planes[4])
{
    uint8_t *px   = planar_pixels(hw, off);
    int      mode = hw->con->mode;
    for(int p = 0; p < 4; p++) hw->planes[(uint32_t)p * 65536u + off] = planes[p];
    if(px == NULL) return;
    for(int i = 0; i < 8; i++)
    {
        unsigned v = 0;
        for(int p = 0; p < 4; p++)
            if(planes[p] & (0x80 >> i)) v |= 1u << p;
        px[i] = from_planes(mode, v);
    }
}

static uint8_t planar_read(rbhw *hw, uint32_t off)
{
    planar_load(hw, off, hw->latch);
    if(!(hw->gc[5] & 0x08)) return hw->latch[hw->gc[4] & 3];
    /* Read mode 1: a bit for each pixel whose planes, those colour don't care keeps, are colour compare's. */
    uint8_t result = 0;
    for(int bit = 0; bit < 8; bit++)
    {
        bool match = true;
        for(int p = 0; p < 4 && match; p++)
            if((hw->gc[7] >> p) & 1) match = ((hw->latch[p] >> bit) & 1) == ((hw->gc[2] >> p) & 1);
        if(match) result |= (uint8_t)(1u << bit);
    }
    return result;
}

static uint8_t alu(int function, uint8_t v, uint8_t latch)
{
    switch(function)
    {
        case 1:
            return v & latch;
        case 2:
            return v | latch;
        case 3:
            return v ^ latch;
        default:
            return v;
    }
}

static void planar_write(rbhw *hw, uint32_t off, uint8_t data)
{
    uint8_t planes[4];
    planar_load(hw, off, planes);
    int     rotate = hw->gc[3] & 7, function = (hw->gc[3] >> 3) & 3, write_mode = hw->gc[5] & 3;
    uint8_t rotated = (uint8_t)((data >> rotate) | (data << ((8 - rotate) & 7)));
    uint8_t mask    = hw->gc[8];
    for(int p = 0; p < 4; p++)
    {
        if(!((hw->seq[2] >> p) & 1)) continue;
        uint8_t latch = hw->latch[p], v;
        switch(write_mode)
        {
            case 0:
                v = (hw->gc[1] >> p) & 1 ? ((hw->gc[0] >> p) & 1 ? 0xFF : 0x00) : rotated;
                v = alu(function, v, latch);
                v = (uint8_t)((v & mask) | (latch & ~mask));
                break;
            case 1:
                v = latch;
                break;
            case 2:
                v = (data >> p) & 1 ? 0xFF : 0x00;
                v = alu(function, v, latch);
                v = (uint8_t)((v & mask) | (latch & ~mask));
                break;
            default:
            {
                uint8_t m3 = rotated & mask;
                v          = (hw->gc[0] >> p) & 1 ? 0xFF : 0x00;
                v          = alu(function, v, latch);
                v          = (uint8_t)((v & m3) | (latch & ~m3));
                break;
            }
        }
        planes[p] = v;
    }
    planar_store(hw, off, planes);
}

/** SCREEN 1 and 2's pixels of a byte at B800h: lines in two banks of 8 KB, even ones first; NULL beyond them. */
static uint8_t *cga_pixels(rbhw *hw, uint32_t off, int *count)
{
    const rbg_screen *s    = hw->con->gfx;
    const rbg_mode   *m    = s->mode;
    uint32_t          bank = off >> 13, within = off & 0x1FFF, row = within / 80;
    uint32_t          y = row * 2 + bank;
    if(off >= 0x4000 || y >= (uint32_t)m->height || s->page[0] == NULL) return NULL;
    *count = m->number == 1 ? 4 : 8;
    return s->page[0] + y * (uint32_t)m->width + (within % 80) * (uint32_t)*count;
}

bool rbhw_video_read(rbhw *hw, uint32_t linear, uint8_t *value)
{
    rbhw_vga_sync(hw);
    rbs_console *c = hw->con;
    if(c->mode == 0)
    {
        if(linear < 0xB8000) return false;
        *value = c->vram[linear - 0xB8000];
        return true;
    }
    if(c->gfx == NULL || c->gfx->mode == NULL) return false;
    if(c->mode == 1 || c->mode == 2)
    {
        if(linear < 0xB8000) return false;
        int      n;
        uint8_t *px = cga_pixels(hw, linear - 0xB8000, &n);
        if(px == NULL)
        {
            *value = hw->ram[linear];
            return true;
        }
        uint8_t v = 0;
        for(int i = 0; i < n; i++)
            v |= n == 4 ? (uint8_t)((px[i] & 3) << (6 - 2 * i)) : (uint8_t)((px[i] & 1) << (7 - i));
        *value = v;
        return true;
    }
    if(linear >= 0xB0000) return false;
    uint32_t off = linear - 0xA0000;
    if(c->mode == 13)
    {
        *value = off < 64000 && c->gfx->page[0] != NULL ? c->gfx->page[0][off] : hw->ram[linear];
        return true;
    }
    *value = planar_read(hw, off);
    return true;
}

bool rbhw_video_write(rbhw *hw, uint32_t linear, uint8_t value)
{
    rbhw_vga_sync(hw);
    rbs_console *c = hw->con;
    if(c->mode == 0)
    {
        if(linear < 0xB8000) return false;
        c->vram[linear - 0xB8000] = value;
        return true;
    }
    if(c->gfx == NULL || c->gfx->mode == NULL) return false;
    if(c->mode == 1 || c->mode == 2)
    {
        if(linear < 0xB8000) return false;
        int      n;
        uint8_t *px = cga_pixels(hw, linear - 0xB8000, &n);
        if(px == NULL)
        {
            hw->ram[linear] = value;
            return true;
        }
        for(int i = 0; i < n; i++)
            px[i] = n == 4 ? (uint8_t)((value >> (6 - 2 * i)) & 3) : (uint8_t)((value >> (7 - i)) & 1);
        return true;
    }
    if(linear >= 0xB0000) return false;
    uint32_t off = linear - 0xA0000;
    if(c->mode == 13)
    {
        if(off < 64000 && c->gfx->page[0] != NULL)
            c->gfx->page[0][off] = value;
        else
            hw->ram[linear] = value;
        return true;
    }
    planar_write(hw, off, value);
    return true;
}

/* Ports */

/** Input status 1 (3DAh): the vertical retrace, 70 times a second, which a read in a frame that showed none sees. */
static uint8_t input_status(rbhw *hw)
{
    uint64_t now     = rbhw_now(hw);
    uint64_t frame   = now * 70 / 1000000;
    uint64_t phase   = now * 70 % 1000000;
    bool     retrace = phase < 110000;                        /* The vertical blank: 49 of 449 lines. */
    if(!retrace && frame > hw->retrace_frame) retrace = true; /* A slow reader still sees each frame's retrace. */
    if(retrace) hw->retrace_frame = frame;
    hw->hsync   = !hw->hsync;
    hw->ac_data = false;
    return (uint8_t)((retrace ? 0x08 : 0) | (retrace || hw->hsync ? 0x01 : 0));
}

uint8_t rbhw_vga_port_read(rbhw *hw, uint16_t port, bool *handled)
{
    rbhw_vga_sync(hw);
    *handled = true;
    switch(port)
    {
        case 0x3C0:
            return hw->ac_index;
        case 0x3C1:
            return (hw->ac_index & 0x1F) < sizeof(hw->ac) ? hw->ac[hw->ac_index & 0x1F] : 0;
        case 0x3C2:
            return 0x10;
        case 0x3C3:
            return 0;
        case 0x3C4:
            return hw->seq_index;
        case 0x3C5:
            return hw->seq_index < sizeof(hw->seq) ? hw->seq[hw->seq_index] : 0xFF;
        case 0x3C6:
            return hw->pel_mask;
        case 0x3C7:
            return hw->dac_state;
        case 0x3C8:
            return hw->dac_write;
        case 0x3C9:
        {
            uint8_t v = hw->dac[hw->dac_read][hw->dac_step_read];
            if(++hw->dac_step_read == 3)
            {
                hw->dac_step_read = 0;
                hw->dac_read++;
            }
            return v;
        }
        case 0x3CA:
            return 0;
        case 0x3CC:
            return hw->misc;
        case 0x3CE:
            return hw->gc_index;
        case 0x3CF:
            return hw->gc_index < sizeof(hw->gc) ? hw->gc[hw->gc_index] : 0xFF;
        case 0x3D4:
            return hw->crtc_index;
        case 0x3D5:
            return hw->crtc_index < sizeof(hw->crtc) ? hw->crtc[hw->crtc_index] : 0xFF;
        case 0x3DA:
            return input_status(hw);
        default:
            *handled = false;
            return 0xFF;
    }
}

void rbhw_vga_port_write(rbhw *hw, uint16_t port, uint8_t value, bool *handled)
{
    rbhw_vga_sync(hw);
    *handled = true;
    switch(port)
    {
        case 0x3C0:
            if(!hw->ac_data)
                hw->ac_index = value & 0x3F;
            else
                rbhw_ac_set(hw, hw->ac_index & 0x1F, value);
            hw->ac_data = !hw->ac_data;
            return;
        case 0x3C2:
            hw->misc = value;
            return;
        case 0x3C4:
            hw->seq_index = value;
            return;
        case 0x3C5:
            if(hw->seq_index < sizeof(hw->seq)) hw->seq[hw->seq_index] = value;
            return;
        case 0x3C6:
            hw->pel_mask = value;
            return;
        case 0x3C7:
            hw->dac_read      = value;
            hw->dac_step_read = 0;
            hw->dac_state     = 3;
            return;
        case 0x3C8:
            hw->dac_write      = value;
            hw->dac_step_write = 0;
            hw->dac_state      = 0;
            return;
        case 0x3C9:
            hw->dac_pending[hw->dac_step_write++] = value;
            if(hw->dac_step_write == 3)
            {
                rbhw_dac_set(hw, hw->dac_write++, hw->dac_pending[0], hw->dac_pending[1], hw->dac_pending[2]);
                hw->dac_step_write = 0;
            }
            return;
        case 0x3CE:
            hw->gc_index = value;
            return;
        case 0x3CF:
            if(hw->gc_index < sizeof(hw->gc)) hw->gc[hw->gc_index] = value;
            return;
        case 0x3D4:
            hw->crtc_index = value;
            return;
        case 0x3D5:
            if(hw->crtc_index < sizeof(hw->crtc)) hw->crtc[hw->crtc_index] = value;
            return;
        default:
            *handled = false;
            return;
    }
}