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
 * @file screen.c
 * @brief The graphics modes, their pages and palettes: SCREEN, COLOR, PALETTE, PCOPY and CLS (D322).
 *
 * The modes are QBasic's on a VGA, as measured: their pages, their default palettes, and what COLOR and PALETTE take
 * in each. A palette holds colours as the mode's PALETTE takes them; rbg_rgb() turns them into what a VGA shows.
 */

#include <stdlib.h>
#include <string.h>

#include "graphics/internal.h"

static const rbg_mode modes[] = {
    { 1, 320, 200, 1, 1, 2,   4,  RBG_COLORS_CGA, 40, 25,  8, 213,  3},
    { 2, 640, 200, 1, 1, 1,   2,  RBG_COLORS_CGA, 80, 25,  8, 107,  1},
    { 7, 320, 200, 8, 4, 1,  16,  RBG_COLORS_CGA, 40, 25,  8, 213, 15},
    { 8, 640, 200, 4, 4, 1,  16,  RBG_COLORS_CGA, 80, 25,  8, 107, 15},
    { 9, 640, 350, 2, 4, 1,  16,  RBG_COLORS_EGA, 80, 25, 14, 187, 15},
    {10, 640, 350, 2, 2, 1,   4, RBG_COLORS_MONO, 80, 25, 14, 187,  3},
    {11, 640, 480, 1, 1, 1,   2,  RBG_COLORS_VGA, 80, 30, 16, 256,  1},
    {12, 640, 480, 1, 4, 1,  16,  RBG_COLORS_VGA, 80, 30, 16, 256, 15},
    {13, 320, 200, 1, 1, 8, 256,  RBG_COLORS_VGA, 40, 25,  8, 213, 15},
};

/** The VGA BIOS's 256 colours, which SCREEN 13 starts with; SCREEN 12 takes the first 16. */
static const int32_t vga_colors[256] = {
    0x000000, 0x2A0000, 0x002A00, 0x2A2A00, 0x00002A, 0x2A002A, 0x00152A, 0x2A2A2A, 0x151515, 0x3F1515, 0x153F15,
    0x3F3F15, 0x15153F, 0x3F153F, 0x153F3F, 0x3F3F3F, 0x000000, 0x050505, 0x080808, 0x0B0B0B, 0x0E0E0E, 0x111111,
    0x141414, 0x181818, 0x1C1C1C, 0x202020, 0x242424, 0x282828, 0x2D2D2D, 0x323232, 0x383838, 0x3F3F3F, 0x3F0000,
    0x3F0010, 0x3F001F, 0x3F002F, 0x3F003F, 0x2F003F, 0x1F003F, 0x10003F, 0x00003F, 0x00103F, 0x001F3F, 0x002F3F,
    0x003F3F, 0x003F2F, 0x003F1F, 0x003F10, 0x003F00, 0x103F00, 0x1F3F00, 0x2F3F00, 0x3F3F00, 0x3F2F00, 0x3F1F00,
    0x3F1000, 0x3F1F1F, 0x3F1F27, 0x3F1F2F, 0x3F1F37, 0x3F1F3F, 0x371F3F, 0x2F1F3F, 0x271F3F, 0x1F1F3F, 0x1F273F,
    0x1F2F3F, 0x1F373F, 0x1F3F3F, 0x1F3F37, 0x1F3F2F, 0x1F3F27, 0x1F3F1F, 0x273F1F, 0x2F3F1F, 0x373F1F, 0x3F3F1F,
    0x3F371F, 0x3F2F1F, 0x3F271F, 0x3F2D2D, 0x3F2D31, 0x3F2D36, 0x3F2D3A, 0x3F2D3F, 0x3A2D3F, 0x362D3F, 0x312D3F,
    0x2D2D3F, 0x2D313F, 0x2D363F, 0x2D3A3F, 0x2D3F3F, 0x2D3F3A, 0x2D3F36, 0x2D3F31, 0x2D3F2D, 0x313F2D, 0x363F2D,
    0x3A3F2D, 0x3F3F2D, 0x3F3A2D, 0x3F362D, 0x3F312D, 0x1C0000, 0x1C0007, 0x1C000E, 0x1C0015, 0x1C001C, 0x15001C,
    0x0E001C, 0x07001C, 0x00001C, 0x00071C, 0x000E1C, 0x00151C, 0x001C1C, 0x001C15, 0x001C0E, 0x001C07, 0x001C00,
    0x071C00, 0x0E1C00, 0x151C00, 0x1C1C00, 0x1C1500, 0x1C0E00, 0x1C0700, 0x1C0E0E, 0x1C0E11, 0x1C0E15, 0x1C0E18,
    0x1C0E1C, 0x180E1C, 0x150E1C, 0x110E1C, 0x0E0E1C, 0x0E111C, 0x0E151C, 0x0E181C, 0x0E1C1C, 0x0E1C18, 0x0E1C15,
    0x0E1C11, 0x0E1C0E, 0x111C0E, 0x151C0E, 0x181C0E, 0x1C1C0E, 0x1C180E, 0x1C150E, 0x1C110E, 0x1C1414, 0x1C1416,
    0x1C1418, 0x1C141A, 0x1C141C, 0x1A141C, 0x18141C, 0x16141C, 0x14141C, 0x14161C, 0x14181C, 0x141A1C, 0x141C1C,
    0x141C1A, 0x141C18, 0x141C16, 0x141C14, 0x161C14, 0x181C14, 0x1A1C14, 0x1C1C14, 0x1C1A14, 0x1C1814, 0x1C1614,
    0x100000, 0x100004, 0x100008, 0x10000C, 0x100010, 0x0C0010, 0x080010, 0x040010, 0x000010, 0x000410, 0x000810,
    0x000C10, 0x001010, 0x00100C, 0x001008, 0x001004, 0x001000, 0x041000, 0x081000, 0x0C1000, 0x101000, 0x100C00,
    0x100800, 0x100400, 0x100808, 0x10080A, 0x10080C, 0x10080E, 0x100810, 0x0E0810, 0x0C0810, 0x0A0810, 0x080810,
    0x080A10, 0x080C10, 0x080E10, 0x081010, 0x08100E, 0x08100C, 0x08100A, 0x081008, 0x0A1008, 0x0C1008, 0x0E1008,
    0x101008, 0x100E08, 0x100C08, 0x100A08, 0x100B0B, 0x100B0C, 0x100B0D, 0x100B0F, 0x100B10, 0x0F0B10, 0x0D0B10,
    0x0C0B10, 0x0B0B10, 0x0B0C10, 0x0B0D10, 0x0B0F10, 0x0B1010, 0x0B100F, 0x0B100D, 0x0B100C, 0x0B100B, 0x0C100B,
    0x0D100B, 0x0F100B, 0x10100B, 0x100F0B, 0x100D0B, 0x100C0B, 0x000000, 0x000000, 0x000000, 0x000000, 0x000000,
    0x000000, 0x000000, 0x000000,
};

/** The CGA's 16 colours, as a VGA shows the 200-line modes' (bright colours 8 to 15, brown at 6). */
static const uint32_t cga_rgb[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF,
};

const rbg_mode *rbg_mode_info(int number)
{
    for(size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); i++)
        if(modes[i].number == number) return &modes[i];
    return NULL;
}

/** SCREEN 0's palette, as a VGA's text mode starts: the EGA's colours of the CGA's 16. */
static void text_palette(rbg_screen *s)
{
    memset(s->palette, 0, sizeof(s->palette));
    for(int i = 0; i < 16; i++) s->palette[i] = i < 8 ? i : 56 + i - 8;
    s->palette[6] = 20;
}

void rbg_init(rbg_screen *s)
{
    memset(s, 0, sizeof(*s));
    s->draw_scale = 4;
    text_palette(s);
}

void rbg_free(rbg_screen *s)
{
    for(int i = 0; i < RBG_MAX_PAGES; i++)
    {
        free(s->page[i]);
        s->page[i] = NULL;
    }
    s->mode = NULL;
}

/** SCREEN 1's colours of attributes 1 to 3 in each of COLOR's palettes, bright as QBasic sets them. */
static const int32_t cga_palettes[2][3] = {
    {10, 12, 14},
    {11, 13, 15},
};

static void default_palette(rbg_screen *s)
{
    const rbg_mode *m = s->mode;
    if(m == NULL)
    {
        text_palette(s);
        return;
    }
    memset(s->palette, 0, sizeof(s->palette));
    s->palette_set = 0;
    s->cga_palette = 1;
    switch(m->number)
    {
        case 1:
            for(int i = 0; i < 3; i++) s->palette[i + 1] = cga_palettes[1][i];
            break;
        case 2:
            s->palette[1] = 15;
            break;
        case 7:
        case 8:
            for(int i = 0; i < 16; i++) s->palette[i] = i;
            break;
        case 9:
            for(int i = 0; i < 16; i++) s->palette[i] = i < 8 ? i : 56 + i - 8;
            s->palette[6] = 20;
            break;
        case 10:
            s->palette[1] = 4;
            s->palette[2] = 6;
            s->palette[3] = 8;
            break;
        case 11:
            s->palette[1] = 0x3F3F3F;
            break;
        case 12:
            for(int i = 0; i < 16; i++) s->palette[i] = vga_colors[i];
            break;
        default:
            for(int i = 0; i < 256; i++) s->palette[i] = vga_colors[i];
            break;
    }
}

int rbg_screen_set(rbg_screen *s, int mode, int apage, int vpage)
{
    const rbg_mode *m           = s->mode;
    bool            change      = mode >= 0 && (m == NULL ? mode != 0 : mode != m->number);
    bool            apage_given = apage >= 0;

    if(mode == 0 || (mode < 0 && m == NULL))
    {
        if(apage > 0 || vpage > 0) return RB_ERR_ILLEGAL_FUNCTION_CALL;
        rbg_free(s);
        /* Leaving a graphics mode sets the text mode up again, its palette too; SCREEN 0 in SCREEN 0 keeps it. */
        if(m != NULL) text_palette(s);
        return RBG_OK;
    }
    if(change)
    {
        m = rbg_mode_info(mode);
        if(m == NULL) return RB_ERR_ILLEGAL_FUNCTION_CALL;
        if(apage < 0) apage = 0;
    }
    else if(apage < 0)
        apage = s->active_page;
    if(vpage < 0) vpage = apage_given ? apage : change ? 0 : s->visual_page;
    if(apage >= m->pages || vpage >= m->pages) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(change)
    {
        uint8_t *pages[RBG_MAX_PAGES] = {0};
        for(int i = 0; i < m->pages; i++)
        {
            pages[i] = calloc((size_t)m->width * (size_t)m->height, 1);
            if(pages[i] == NULL)
            {
                for(int j = 0; j < i; j++) free(pages[j]);
                return RB_ERR_OUT_OF_MEMORY;
            }
        }
        rbg_free(s);
        rbg_init(s);
        memcpy(s->page, pages, sizeof(pages));
        s->mode       = m;
        s->foreground = m->foreground;
        s->draw_color = m->foreground;
        s->view_x2    = m->width - 1;
        s->view_y2    = m->height - 1;
        default_palette(s);
    }
    s->active_page = apage;
    s->visual_page = vpage;
    if(change) rbg_cursor_centre(s);
    return RBG_OK;
}

int rbg_color(rbg_screen *s, bool has_first, long first, bool has_second, long second)
{
    const rbg_mode *m = s->mode;
    if(m == NULL) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    switch(m->number)
    {
        case 1:
            /* COLOR background, palette: the foreground is always 3. */
            if((has_first && (first < 0 || first > 255)) || (has_second && (second < 0 || second > 255)))
                return RB_ERR_ILLEGAL_FUNCTION_CALL;
            if(has_first) s->palette[0] = (int32_t)(first & 15);
            if(has_second)
            {
                s->cga_palette = (int)(second & 1);
                for(int i = 1; i < 4; i++)
                    if(!(s->palette_set & (1u << i))) s->palette[i] = cga_palettes[s->cga_palette][i - 1];
            }
            return RBG_OK;
        case 2:
        case 11:
            return RB_ERR_ILLEGAL_FUNCTION_CALL;
        default:
            break;
    }
    long backgrounds = m->colors == RBG_COLORS_EGA ? 64 : m->colors == RBG_COLORS_MONO ? 9 : 16;
    if(has_second && (m->colors == RBG_COLORS_VGA || second < 0 || second >= backgrounds))
        return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(has_first && (first < 0 || first >= m->attributes)) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(has_first) s->foreground = (int)first;
    if(has_second) s->palette[0] = (int32_t)second;
    return RBG_OK;
}

/** Checks a colour PALETTE gives in the mode; SCREEN 0 (m NULL) takes the EGA's. */
static bool palette_color_valid(const rbg_mode *m, long color)
{
    switch(m == NULL ? RBG_COLORS_EGA : m->colors)
    {
        case RBG_COLORS_CGA:
            return color >= 0 && color < 16;
        case RBG_COLORS_EGA:
            return color >= 0 && color < 64;
        case RBG_COLORS_MONO:
            return color >= 0 && color < 9;
        default:
            return color >= 0 && (color & ~0x3F3F3FL) == 0;
    }
}

/** The attributes PALETTE gives colours to: SCREEN 0's 16, or the mode's. */
static int palette_attributes(const rbg_mode *m) { return m == NULL ? 16 : m->attributes; }

/** Checks what PALETTE attribute, colour takes: any attribute with a colour of -1, as QBasic checks nothing else. */
static int palette_check(const rbg_mode *m, long attribute, long color)
{
    if(color == -1) return RBG_OK;
    if(attribute < 0 || attribute >= palette_attributes(m)) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(!palette_color_valid(m, color)) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    return RBG_OK;
}

int rbg_palette(rbg_screen *s, long attribute, long color)
{
    const rbg_mode *m   = s->mode;
    int             err = palette_check(m, attribute, color);
    if(err || color == -1) return err;
    s->palette[attribute] = (int32_t)color;
    if(m != NULL && m->number == 1) s->palette_set |= (uint16_t)(1u << attribute);
    return RBG_OK;
}

int rbg_palette_reset(rbg_screen *s)
{
    default_palette(s);
    return RBG_OK;
}

int rbg_palette_using(rbg_screen *s, const int32_t *colors, size_t count)
{
    const rbg_mode *m = s->mode;
    int             n = palette_attributes(m);
    if(count < (size_t)n) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    /* QBasic checks every colour before it changes any. */
    for(int i = 0; i < n; i++)
        if(palette_check(m, i, colors[i])) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    for(int i = 0; i < n; i++) rbg_palette(s, i, colors[i]);
    return RBG_OK;
}

/** A VGA DAC's 6-bit level as 8 bits. */
static uint32_t level8(uint32_t v) { return (v * 255 + 31) / 63; }

uint32_t rbg_rgb(const rbg_screen *s, int attribute, bool blink)
{
    const rbg_mode *m = s->mode;
    if(attribute < 0 || attribute >= palette_attributes(m)) return 0;
    uint32_t c = (uint32_t)s->palette[attribute];
    switch(m == NULL ? RBG_COLORS_EGA : m->colors)
    {
        case RBG_COLORS_CGA:
            return cga_rgb[c & 15];
        case RBG_COLORS_EGA:
        {
            /* rgbRGB: the primary bits give two thirds of a component, the secondary ones a third. */
            uint32_t r = (c & 4 ? 0xAA : 0) + (c & 32 ? 0x55 : 0);
            uint32_t g = (c & 2 ? 0xAA : 0) + (c & 16 ? 0x55 : 0);
            uint32_t b = (c & 1 ? 0xAA : 0) + (c & 8 ? 0x55 : 0);
            return r << 16 | g << 8 | b;
        }
        case RBG_COLORS_MONO:
        {
            /* Each colour is a level, then its blinking phase's: off, on, bright. */
            static const uint32_t levels[3] = {0x000000, 0xAAAAAA, 0xFFFFFF};
            return levels[blink ? c % 3 : c / 3 % 3];
        }
        default:
            return level8(c & 63) << 16 | level8(c >> 8 & 63) << 8 | level8(c >> 16 & 63);
    }
}

int rbg_pcopy(rbg_screen *s, int source, int destination)
{
    const rbg_mode *m = s->mode;
    if(m == NULL || source < 0 || destination < 0 || source >= m->pages || destination >= m->pages)
        return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(source != destination) memcpy(s->page[destination], s->page[source], (size_t)m->width * (size_t)m->height);
    return RBG_OK;
}

int rbg_cls(rbg_screen *s)
{
    const rbg_mode *m = s->mode;
    if(m == NULL) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    uint8_t *p = s->page[s->active_page];
    for(int y = s->view_y1; y <= s->view_y2; y++)
        memset(p + (size_t)y * (size_t)m->width + (size_t)s->view_x1, 0, (size_t)(s->view_x2 - s->view_x1 + 1));
    rbg_cursor_centre(s);
    return RBG_OK;
}