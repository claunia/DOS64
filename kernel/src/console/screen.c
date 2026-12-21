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
 * @brief The text screen: a grid of character cells drawn on the framebuffer.
 *
 * The cells are drawn at the largest integer scale that fits, centred, inside a border; 40-column modes have cells
 * twice as wide. A copy of what is on the framebuffer lets screen_flush() redraw only the cells that changed. Like VGA
 * text memory, there are several pages, each with its own cursor; the console writes to the one shown.
 *
 * Colours go through VGA's two steps: an attribute's colour picks one of 16 palette registers, whose value picks one
 * of 256 DAC entries. The border is a DAC entry too. The fonts are RAM copies of the built-in ones that programs may
 * change; setting a mode puts the built-in glyphs back.
 *
 * The start-up logo the loader read (D271) covers the screen while DOS64 starts: the cells change behind it, unseen,
 * until something takes it away, when they are all drawn again.
 */

#include <base/string.h>

#include "arch/cpu.h"
#include "audio/beep.h"
#include "console/graphics.h"
#include "console/screen.h"
#include "core/kernel.h"
#include "core/work.h"
#include "dev/font.h"
#include "dev/framebuffer.h"
#include "dev/timer.h"
#include "mm/pmm.h"

#define LOGO_WIDTH_PART  3  ///< The logo is at most 2/3 of the screen's width...
#define LOGO_HEIGHT_PART 2  ///< ...and half its height, scaled down to fit.

#define FLUSH_INTERVAL 16  ///< Milliseconds between batched redraws.
#define CELL_DOTS      9   ///< A character cell's dots across, as VGA's text modes clock them: the glyph's 8 and one.
#define MAX_SCALE      8
#define NOT_DRAWN      0xFFFFFFFFU
#define CURSOR_BLINK   229  ///< Milliseconds between cursor blinks, as on VGA.
#define TEXT_BLINK     457  ///< Milliseconds between blinking text phases, as on VGA.

/// Bits of a cell's appearance above the character and attribute.
#define LOOK_CURSOR 0x10000U   ///< The cursor is drawn over the cell.
#define LOOK_HIDDEN 0x20000U   ///< Blinking text in its off phase: only the background shows.
#define LOOK_LEFT   0x40000U   ///< The left half of a character of two bytes; bits 24-31 hold its trail byte.
#define LOOK_RIGHT  0x80000U   ///< The right half of a character of two bytes; bits 24-31 hold its lead byte.
#define LOOK_MOUSE  0x100000U  ///< The mouse's hardware text cursor is drawn over the cell.

/// The palette registers of VGA's text modes: EGA's 64-colour indices of the 16 CGA colours.
static const uint8_t default_palette[16] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x14, 0x07,
                                            0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F};

#define PAGE_CELLS (SCREEN_MAX_ROWS * SCREEN_COLUMNS)

typedef struct
{
    uint32_t column;
    uint32_t row;
} cursor_position;

static struct
{
    bool            ready;
    uint32_t        columns;
    uint32_t        rows;
    uint32_t        pages;
    uint32_t        page;  ///< The page shown.
    bool            mono;
    uint32_t        cell_height;
    const uint8_t  *font;             ///< 256 glyphs of cell_height rows.
    uint32_t        scale;            ///< Pixels down for each of a cell's lines.
    uint32_t        cell_width;       ///< Pixels across a cell.
    uint8_t         dots[CELL_DOTS];  ///< Pixels across each of a cell's dots, which make cell_width.
    uint32_t        origin_x;
    uint32_t        origin_y;
    uint32_t        colors[16];   ///< The 16 attribute colours in the framebuffer's pixel format.
    uint8_t         palette[16];  ///< The palette registers: DAC entries of the attribute colours.
    uint8_t         border;       ///< The DAC entry of the border.
    uint8_t         dac[256][3];
    uint8_t         attribute;
    cursor_position cursor[SCREEN_PAGES];
    uint8_t         cursor_start;
    uint8_t         cursor_end;
    bool            cursor_hidden;
    bool            blink;
    volatile bool   cursor_phase;  ///< True while the blinking cursor is shown.
    volatile bool   text_phase;    ///< True while blinking text is shown.
    bool            flash;         ///< Every cell is drawn with its colours swapped: ShowSounds's flash.
    volatile bool   dirty;
    volatile bool   flush_queued;
    bool            mapped;  ///< A program may change the cells without telling.
} screen;

static uint16_t (*cells)[PAGE_CELLS];  ///< SCREEN_PAGES pages, in pages of their own for mapping into programs.

#define CELL_PAGES ((SCREEN_PAGES * PAGE_CELLS * sizeof(uint16_t) + PAGE_SIZE - 1) / PAGE_SIZE)
static uint32_t drawn[PAGE_CELLS];  ///< What each cell on the framebuffer shows, or NOT_DRAWN.
static uint8_t  font16[256][16];    ///< The font of 25-row modes.
static uint8_t  font8[256][8];      ///< The font of 43- and 50-row modes.

static const uint8_t *codepage_font16 = &font_cp437_8x16[0][0];  ///< The code page's fonts, which modes start with.
static const uint8_t *codepage_font8  = &font_cp437_8x8[0][0];

/// A double-byte code page shown (D056): its lead bytes and the glyphs of its pairs.
static struct
{
    bool              active;
    bool              lead[256];
    screen_wide_glyph glyph;
    bool              trail_next;  ///< The teletype wrote a lead byte: the next byte is its trail byte.
} dbcs;

#define OVERLAY_CELLS (SCREEN_COLUMNS * 4)  ///< Cells an overlay may have.

/// Cells shown over the screen without changing it, an input method's conversion line and candidates (D060).
static struct
{
    uint32_t column, row, count;
    int32_t  cursor;  ///< The cell the cursor is shown on, or -1.
    uint16_t cells[OVERLAY_CELLS];
} overlays[SCREEN_OVERLAYS];

/// The overlays laid out on the screen: the cells they cover and the cursor one of them shows.
static struct
{
    uint16_t cells[PAGE_CELLS];
    bool     covered[PAGE_CELLS];
    bool     rows[SCREEN_MAX_ROWS];  ///< Rows with covered cells.
    bool     any;
    bool     has_cursor;
    uint32_t cursor_column, cursor_row;
} shown;

/// The mouse cursor (D066): the cell under it shown ANDed with one mask and XORed with the other, or scan lines.
static struct
{
    bool     shown, hardware;
    uint32_t column, row;
    uint16_t and_mask, xor_mask;
} pointer;

static void place_overlays(void);
static void draw_logo(void);

/// The start-up logo (D271): shown over the text, and leaving once something asked it to.
static struct
{
    bool          shown;
    volatile bool leaving;
} logo;

uint32_t screen_columns(void) { return screen.columns; }

uint32_t screen_rows(void) { return screen.rows; }

uint32_t screen_pages(void) { return screen.pages; }

uint32_t screen_page(void) { return screen.page; }

bool screen_mono(void) { return screen.mono; }

/**
 * Chooses the scale and position of the text area for the current mode, and blanks the border.
 *
 * Cells are 9 dots across, as VGA's text modes clock them (720 by 400 in 80 by 25). The lines are scaled by the most
 * the screen's height takes, and the dots as much across, 40-column modes doubling them; a screen too narrow for that
 * gives each cell what it has, as a monitor squeezed VGA's 720 dots into its width: the dots that get a pixel less are
 * the last, the glyph's eighth column, which VGA's font leaves blank but in line-drawing characters, and the ninth.
 */
static void layout(void)
{
    uint32_t height = screen.rows * screen.cell_height;
    uint32_t sy     = framebuffer_height() / height;

    if(sy < 1) sy = 1;
    if(sy > MAX_SCALE) sy = MAX_SCALE;

    uint32_t width = CELL_DOTS * sy * (SCREEN_COLUMNS / screen.columns), most = framebuffer_width() / screen.columns;

    if(width > most) width = most;
    if(width < 1) width = 1;

    screen.scale      = sy;
    screen.cell_width = width;

    for(uint32_t i = 0; i < CELL_DOTS; i++)
        screen.dots[i] = (uint8_t)(width / CELL_DOTS + (i < width % CELL_DOTS ? 1 : 0));

    uint32_t across = width * screen.columns;

    screen.origin_x = framebuffer_width() > across ? (framebuffer_width() - across) / 2 : 0;
    screen.origin_y =
        framebuffer_height() > height * screen.scale ? (framebuffer_height() - height * screen.scale) / 2 : 0;

    for(uint32_t i = 0; i < PAGE_CELLS; i++) drawn[i] = NOT_DRAWN;
}

uint32_t screen_dac_rgb(uint8_t entry)
{ return (uint32_t)screen.dac[entry][0] << 16 | (uint32_t)screen.dac[entry][1] << 8 | screen.dac[entry][2]; }

/** Paints the border around the text area. */
static void draw_border(void)
{
    if(graphics_active()) return;

    uint32_t fw = framebuffer_width(), fh = framebuffer_height();
    uint32_t w = screen.cell_width * screen.columns, h = screen.rows * screen.cell_height * screen.scale;
    uint32_t rgb = screen_dac_rgb(screen.border);

    framebuffer_fill(0, 0, fw, screen.origin_y, rgb);
    framebuffer_fill(0, screen.origin_y + h, fw, fh - screen.origin_y - h, rgb);
    framebuffer_fill(0, screen.origin_y, screen.origin_x, h, rgb);
    framebuffer_fill(screen.origin_x + w, screen.origin_y, fw - screen.origin_x - w, h, rgb);
}

static void mark_dirty(void) { screen.dirty = true; }

/** Works out the attribute colours again after the palette or DAC changed, and redraws everything. */
static void recolor(void)
{
    for(int i = 0; i < 16; i++) screen.colors[i] = framebuffer_color(screen_dac_rgb(screen.palette[i]));

    graphics_invalidate();

    if(screen.scale && !graphics_active()) draw_border();

    for(uint32_t i = 0; i < PAGE_CELLS; i++) drawn[i] = NOT_DRAWN;

    mark_dirty();
}

void screen_reset_colors(void)
{
    // EGA's 64 colours, as the VGA BIOS loads them for text modes: bits 2, 1 and 0 add two thirds of red, green and
    // blue, bits 5, 4 and 3 one third.
    for(uint32_t i = 0; i < 256; i++)
        for(uint32_t c = 0; c < 3; c++)
            screen.dac[i][c] = i < 64 ? (uint8_t)((i >> (2 - c) & 1) * 0xAA + (i >> (5 - c) & 1) * 0x55) : 0;

    base_memcpy(screen.palette, default_palette, sizeof(screen.palette));
    screen.border = 0;
    screen.blink  = true;
    recolor();
}

void screen_reset_colors_256(void)
{
    // The default VGA 256-colour DAC, in 6-bit steps: the 16 text colours, 16 greys, then nine rings of 24 hues at
    // three intensities and three saturations, and eight blacks.
    static const uint8_t greys[16]     = {0, 5, 8, 11, 14, 17, 20, 24, 28, 32, 36, 40, 45, 50, 56, 63};
    static const uint8_t ring[3][3][2] = {
        {{0, 63}, {31, 63}, {45, 63}},
        {{0, 28}, {14, 28}, {20, 28}},
        {{0, 16},  {8, 16}, {11, 16}}
    };
    uint8_t text[16];

    screen_reset_colors();

    for(uint32_t i = 0; i < 16; i++) text[i] = screen.palette[i];
    for(uint32_t i = 0; i < 16; i++) base_memcpy(screen.dac[i], screen.dac[text[i]], 3);
    for(uint32_t i = 0; i < 16; i++)
        screen.dac[16 + i][0] = screen.dac[16 + i][1] = screen.dac[16 + i][2] = greys[i] * 255 / 63;

    uint32_t entry = 32;

    for(uint32_t intensity = 0; intensity < 3; intensity++)
        for(uint32_t saturation = 0; saturation < 3; saturation++)
        {
            uint32_t low = ring[intensity][saturation][0], high = ring[intensity][saturation][1];

            // 24 hues from blue round through magenta, red, yellow, green and cyan, a quarter of the way from one
            // corner colour to the next at a time.
            static const uint8_t corner[7][3] = {
                {0, 0, 1},
                {1, 0, 1},
                {1, 0, 0},
                {1, 1, 0},
                {0, 1, 0},
                {0, 1, 1},
                {0, 0, 1}
            };

            for(uint32_t hue = 0; hue < 24; hue++, entry++)
                for(uint32_t c = 0; c < 3; c++)
                {
                    uint32_t from = corner[hue / 4][c], to = corner[hue / 4 + 1][c], k = hue % 4;
                    uint32_t value = low + ((high - low) * (from * (4 - k) + to * k) + 2) / 4;

                    screen.dac[entry][c] = (uint8_t)(value * 255 / 63);
                }
        }

    for(; entry < 256; entry++) base_memset(screen.dac[entry], 0, 3);

    for(uint32_t i = 0; i < 16; i++) screen.palette[i] = (uint8_t)i;

    recolor();
}

uint8_t screen_palette_register(uint32_t index) { return screen.palette[index & 0x0F]; }

uint8_t screen_border(void) { return screen.border; }

const uint8_t *screen_glyph(uint32_t height, uint8_t character)
{ return height == 8 ? font8[character] : font16[character]; }

void screen_set_dac(uint32_t first, uint32_t count, const uint8_t *rgb)
{
    for(uint32_t i = 0; i < count && first + i < 256; i++) base_memcpy(screen.dac[first + i], rgb + 3 * i, 3);

    recolor();
}

void screen_get_dac(uint32_t first, uint32_t count, uint8_t *rgb)
{
    for(uint32_t i = 0; i < count && first + i < 256; i++) base_memcpy(rgb + 3 * i, screen.dac[first + i], 3);
}

void screen_set_palette(const uint8_t registers[16], uint8_t border)
{
    base_memcpy(screen.palette, registers, sizeof(screen.palette));
    screen.border = border;
    recolor();
}

void screen_get_palette(uint8_t registers[16], uint8_t *border)
{
    base_memcpy(registers, screen.palette, sizeof(screen.palette));
    *border = screen.border;
}

uint32_t screen_font_height(void) { return screen.cell_height; }

bool screen_load_font(uint32_t height, uint32_t first, uint32_t count, const uint8_t *bitmaps)
{
    if(height == 0 || height > screen.cell_height || first > 255 || count > 256 - first) return false;

    uint8_t *font = screen.cell_height == 16 ? &font16[0][0] : &font8[0][0];

    for(uint32_t i = 0; i < count; i++)
    {
        uint8_t *glyph = font + (first + i) * screen.cell_height;

        base_memcpy(glyph, bitmaps + i * height, height);
        base_memset(glyph + height, 0, screen.cell_height - height);
    }

    for(uint32_t i = 0; i < PAGE_CELLS; i++) drawn[i] = NOT_DRAWN;

    mark_dirty();

    return true;
}

void screen_set_codepage_font(const uint8_t *font16_glyphs, const uint8_t *font8_glyphs)
{
    codepage_font16 = font16_glyphs ? font16_glyphs : &font_cp437_8x16[0][0];
    codepage_font8  = font8_glyphs ? font8_glyphs : &font_cp437_8x8[0][0];

    base_memcpy(font16, codepage_font16, sizeof(font16));
    base_memcpy(font8, codepage_font8, sizeof(font8));

    for(uint32_t i = 0; i < PAGE_CELLS; i++) drawn[i] = NOT_DRAWN;

    mark_dirty();
}

void screen_set_dbcs(const uint8_t *lead_bytes, screen_wide_glyph glyph)
{
    base_memset(dbcs.lead, 0, sizeof(dbcs.lead));

    for(const uint8_t *range = lead_bytes; range && range[0]; range += 2)
        for(uint32_t byte = range[0]; byte <= range[1]; byte++) dbcs.lead[byte] = true;

    dbcs.active     = lead_bytes && glyph;
    dbcs.glyph      = glyph;
    dbcs.trail_next = false;

    for(uint32_t i = 0; i < PAGE_CELLS; i++) drawn[i] = NOT_DRAWN;

    mark_dirty();
}

/** Whether a byte may follow a lead byte as its trail byte. */
static bool trail_byte(uint8_t byte) { return byte >= 0x40; }

/** Whether the cell at @p column starts a character of two bytes with the next one, reading the row from the left. */
static bool pair_at(const uint16_t *row, uint32_t column)
{
    return dbcs.active && dbcs.lead[row[column] & 0xFF] && column + 1 < screen.columns &&
           trail_byte(row[column + 1] & 0xFF);
}

/** Whether the cell at @p column is the right half of a character of two bytes. */
static bool right_half(const uint16_t *row, uint32_t column)
{
    uint32_t at = 0;

    while(at < column) at += pair_at(row, at) ? 2 : 1;

    return at > column;
}

/** Blanks a cell, keeping its colours. */
static void blank_cell(uint16_t *row, uint32_t column) { row[column] = (uint16_t)((row[column] & 0xFF00) | ' '); }

bool screen_get_font(uint32_t height, uint8_t *bitmaps)
{
    if(height != 16 && height != 8) return false;

    base_memcpy(bitmaps, height == 16 ? &font16[0][0] : &font8[0][0], 256 * height);

    return true;
}

/** What screen_save_state() keeps. */
typedef struct
{
    uint32_t        magic;
    uint32_t        columns;
    uint32_t        rows;
    uint32_t        page;
    cursor_position cursor[SCREEN_PAGES];
    uint8_t         mono;
    uint8_t         cursor_start;
    uint8_t         cursor_end;
    uint8_t         cursor_hidden;
    uint8_t         attribute;
    uint8_t         blink;
    uint8_t         border;
    uint8_t         palette[16];
    uint8_t         dac[256][3];
    uint8_t         font16[256][16];
    uint8_t         font8[256][8];
} saved_screen;

#define SAVED_MAGIC 0x5343524EU  ///< "SCRN".

size_t screen_state_size(void) { return sizeof(saved_screen); }

void screen_save_state(void *buffer)
{
    saved_screen *out = buffer;

    out->magic         = SAVED_MAGIC;
    out->columns       = screen.columns;
    out->rows          = screen.rows;
    out->page          = screen.page;
    out->mono          = screen.mono;
    out->cursor_start  = screen.cursor_start;
    out->cursor_end    = screen.cursor_end;
    out->cursor_hidden = screen.cursor_hidden;
    out->attribute     = screen.attribute;
    out->blink         = screen.blink;
    out->border        = screen.border;
    base_memcpy(out->cursor, screen.cursor, sizeof(out->cursor));
    base_memcpy(out->palette, screen.palette, sizeof(out->palette));
    base_memcpy(out->dac, screen.dac, sizeof(out->dac));
    base_memcpy(out->font16, font16, sizeof(font16));
    base_memcpy(out->font8, font8, sizeof(font8));
}

bool screen_restore_state(const void *buffer)
{
    const saved_screen *in = buffer;

    if(in->magic != SAVED_MAGIC || !screen_set_mode(in->columns, in->rows, in->mono, false) || in->page >= screen.pages)
        return false;

    for(uint32_t p = 0; p < SCREEN_PAGES; p++)
        if(in->cursor[p].column >= in->columns || in->cursor[p].row >= in->rows) return false;

    screen.page          = in->page;
    screen.cursor_start  = in->cursor_start & 0x1F;
    screen.cursor_end    = in->cursor_end & 0x1F;
    screen.cursor_hidden = in->cursor_hidden;
    screen.attribute     = in->attribute;
    screen.blink         = in->blink;
    screen.border        = in->border;
    base_memcpy(screen.cursor, in->cursor, sizeof(screen.cursor));
    base_memcpy(screen.palette, in->palette, sizeof(screen.palette));
    base_memcpy(screen.dac, in->dac, sizeof(screen.dac));
    base_memcpy(font16, in->font16, sizeof(font16));
    base_memcpy(font8, in->font8, sizeof(font8));
    recolor();

    return true;
}

static void flush_work(void *argument)
{
    (void)argument;
    screen.flush_queued = false;
    screen_flush();
}

static void on_tick(uint64_t ticks)
{
    if(ticks % CURSOR_BLINK == 0)
    {
        screen.cursor_phase = !screen.cursor_phase;
        screen.dirty        = true;
    }

    if(ticks % TEXT_BLINK == 0)
    {
        screen.text_phase = !screen.text_phase;
        screen.dirty      = screen.dirty || screen.blink;
    }

    if(ticks % FLUSH_INTERVAL == 0 && (screen.mapped || graphics_active())) screen.dirty = true;

    if(ticks % FLUSH_INTERVAL || !screen.dirty || screen.flush_queued) return;

    screen.flush_queued = work_defer(flush_work, NULL);
}

/** Clears every page, shows page 0 and puts the cursors at the top left. */
static void clear_pages(uint8_t attribute)
{
    for(uint32_t p = 0; p < SCREEN_PAGES; p++)
    {
        for(uint32_t i = 0; i < PAGE_CELLS; i++) cells[p][i] = (uint16_t)(' ' | attribute << 8);

        screen.cursor[p] = (cursor_position){0, 0};
    }

    screen.page = 0;
    mark_dirty();
}

bool screen_set_mode(uint32_t columns, uint32_t rows, bool mono, bool clear)
{
    if((columns != 40 && columns != 80) || (rows != 25 && rows != 43 && rows != 50) || (columns == 40 && rows != 25) ||
       (mono && (columns != 80 || rows != 25)))
        return false;

    screen.columns     = columns;
    screen.rows        = rows;
    screen.mono        = mono;
    screen.pages       = rows == 25 ? SCREEN_PAGES : SCREEN_PAGES / 2;
    screen.cell_height = rows == 25 ? 16 : 8;

    // A program that sets a mode wants to be seen.
    screen_logo_hide();

    screen.font = rows == 25 ? &font16[0][0] : &font8[0][0];

    base_memcpy(font16, codepage_font16, sizeof(font16));
    base_memcpy(font8, codepage_font8, sizeof(font8));
    layout();
    draw_border();

    if(clear) clear_pages(screen.attribute);

    // Overlays were placed for the old mode.
    for(uint32_t i = 0; i < SCREEN_OVERLAYS; i++) overlays[i].count = 0;

    place_overlays();
    screen.page = 0;
    mark_dirty();

    return true;
}

bool screen_set_rows(uint32_t rows) { return screen_set_mode(80, rows, false, true); }

bool screen_init(void)
{
    uint64_t physical = pmm_alloc(CELL_PAGES);

    if(!physical) return false;

    cells = phys_to_virt(physical);

    if(!framebuffer_available()) return false;

    screen.cursor_start = 13;
    screen.cursor_end   = 14;
    screen.blink        = true;
    screen.cursor_phase = true;
    screen.text_phase   = true;
    screen.attribute    = SCREEN_DEFAULT_ATTRIBUTE;

    screen_set_mode(80, 25, false, true);
    screen_reset_colors();

    // The start-up logo covers the screen till something takes it away (D271).
    if(boot_info->logo_physical)
    {
        logo.shown = true;
        draw_logo();
    }

    screen.ready = true;
    timer_on_tick(on_tick);
    screen_flush();

    return true;
}

bool screen_set_page(uint32_t page)
{
    if(page >= screen.pages) return false;

    screen.page = page;
    mark_dirty();

    return true;
}

void screen_put_page(uint32_t page, uint32_t column, uint32_t row, uint8_t character, uint8_t attribute)
{
    if(page >= screen.pages || column >= screen.columns || row >= screen.rows) return;

    cells[page][row * SCREEN_COLUMNS + column] = (uint16_t)(character | attribute << 8);

    if(page == screen.page) mark_dirty();
}

uint16_t screen_get_page(uint32_t page, uint32_t column, uint32_t row)
{
    if(page >= screen.pages || column >= screen.columns || row >= screen.rows) return 0;

    return cells[page][row * SCREEN_COLUMNS + column];
}

void screen_put(uint32_t column, uint32_t row, uint8_t character, uint8_t attribute)
{ screen_put_page(screen.page, column, row, character, attribute); }

uint16_t screen_get(uint32_t column, uint32_t row) { return screen_get_page(screen.page, column, row); }

void screen_clear(uint8_t attribute)
{
    for(uint32_t i = 0; i < PAGE_CELLS; i++) cells[screen.page][i] = (uint16_t)(' ' | attribute << 8);

    screen.cursor[screen.page] = (cursor_position){0, 0};
    mark_dirty();
}

void screen_scroll(uint32_t left, uint32_t top, uint32_t right, uint32_t bottom, int lines, uint8_t attribute)
{
    uint16_t *page = cells[screen.page];

    if(right >= screen.columns) right = screen.columns - 1;
    if(bottom >= screen.rows) bottom = screen.rows - 1;
    if(left > right || top > bottom) return;

    uint32_t height = bottom - top + 1;
    uint32_t count  = (uint32_t)(lines < 0 ? -lines : lines);
    uint32_t width  = right - left + 1;
    uint16_t blank  = (uint16_t)(' ' | attribute << 8);

    if(count == 0 || count > height) count = height;

    for(uint32_t i = 0; i < height; i++)
    {
        // Scrolling up copies downwards through the window, scrolling down upwards, so nothing is overwritten early.
        uint32_t row    = lines < 0 ? bottom - i : top + i;
        uint32_t source = lines < 0 ? row - count : row + count;
        bool     inside = i + count < height;  // Rows near the far end are blanked

        for(uint32_t c = 0; c < width; c++)
            page[row * SCREEN_COLUMNS + left + c] = inside ? page[source * SCREEN_COLUMNS + left + c] : blank;
    }

    mark_dirty();
}

void screen_set_attribute(uint8_t attribute) { screen.attribute = attribute; }

uint8_t screen_attribute(void) { return screen.attribute; }

void screen_set_cursor_page(uint32_t page, uint32_t column, uint32_t row)
{
    if(page >= SCREEN_PAGES) return;

    dbcs.trail_next = false;

    screen.cursor[page].column = column < screen.columns ? column : screen.columns - 1;
    screen.cursor[page].row    = row < screen.rows ? row : screen.rows - 1;

    if(page == screen.page) mark_dirty();
}

void screen_get_cursor_page(uint32_t page, uint32_t *column, uint32_t *row)
{
    if(page >= SCREEN_PAGES) page = screen.page;

    *column = screen.cursor[page].column;
    *row    = screen.cursor[page].row;
}

void screen_set_cursor(uint32_t column, uint32_t row) { screen_set_cursor_page(screen.page, column, row); }

void screen_get_cursor(uint32_t *column, uint32_t *row) { screen_get_cursor_page(screen.page, column, row); }

static void new_line(void)
{
    cursor_position *c = &screen.cursor[screen.page];

    c->column = 0;

    if(++c->row >= screen.rows)
    {
        c->row = screen.rows - 1;
        screen_scroll(0, 0, screen.columns - 1, screen.rows - 1, 1, screen.attribute);
    }
}

/**
 * Keeps the characters of two bytes whole before the teletype writes @p ch at the cursor: one that would start in the
 * last column goes to the next line, and the other half of one that is written over is blanked.
 */
static void write_dbcs(uint8_t ch)
{
    cursor_position *c   = &screen.cursor[screen.page];
    uint16_t        *row = cells[screen.page] + c->row * SCREEN_COLUMNS;

    if(dbcs.trail_next)
    {
        // The trail byte of the lead byte just written: they replaced whatever was there.
        dbcs.trail_next = false;
        return;
    }

    bool lead = dbcs.lead[ch];

    if(lead && c->column + 1 >= screen.columns)
    {
        if(right_half(row, c->column)) blank_cell(row, c->column - 1);

        screen_put(c->column, c->row, ' ', screen.attribute);
        new_line();
        row = cells[screen.page] + c->row * SCREEN_COLUMNS;
    }

    if(right_half(row, c->column)) blank_cell(row, c->column - 1);

    // A character of two bytes written over takes its trail byte with it; a new one covers the next cell as well.
    uint32_t next = lead ? c->column + 1 : c->column;

    if(next + 1 < screen.columns && !right_half(row, next) && pair_at(row, next)) blank_cell(row, next + 1);

    dbcs.trail_next = lead;
}

void screen_write(const char *text, size_t length)
{
    cursor_position *c = &screen.cursor[screen.page];

    if(graphics_active())
    {
        graphics_write(text, length, screen.attribute & 0x0F);
        return;
    }

    for(size_t i = 0; i < length; i++)
    {
        unsigned char ch = (unsigned char)text[i];

        switch(ch)
        {
            case '\r':
                c->column       = 0;
                dbcs.trail_next = false;
                break;
            case '\n':
                dbcs.trail_next = false;

                if(++c->row >= screen.rows)
                {
                    c->row = screen.rows - 1;
                    screen_scroll(0, 0, screen.columns - 1, screen.rows - 1, 1, screen.attribute);
                }
                break;
            case '\b':
                dbcs.trail_next = false;

                if(c->column) c->column--;
                break;
            case '\a':
                beep(BEEP_BELL_HZ, BEEP_BELL_MS);
                break;
            default:
                if(dbcs.active) write_dbcs(ch);

                screen_put(c->column, c->row, ch, screen.attribute);

                if(++c->column >= screen.columns) new_line();
        }
    }

    mark_dirty();
}

void screen_get_cursor_shape(uint8_t *start, uint8_t *end)
{
    *start = (uint8_t)(screen.cursor_start | (screen.cursor_hidden ? 0x20 : 0));
    *end   = screen.cursor_end;
}

void screen_set_cursor_shape(uint8_t start, uint8_t end)
{
    screen.cursor_hidden = start & 0x20;
    screen.cursor_start  = start & 0x1F;
    screen.cursor_end    = end & 0x1F;
    mark_dirty();
}

void screen_set_blink(bool enabled)
{
    screen.blink = enabled;
    mark_dirty();
}

bool screen_blink(void) { return screen.blink; }

void screen_set_flash(bool on)
{
    if(screen.flash == on) return;

    screen.flash = on;

    for(uint32_t i = 0; i < PAGE_CELLS; i++) drawn[i] = NOT_DRAWN;

    mark_dirty();
}

/** What a cell looks like on the framebuffer: its character and attribute, the cursor and the blink phase. */
static uint32_t appearance(uint16_t cell, uint32_t column, uint32_t row)
{
    uint32_t        look = cell;
    cursor_position c    = screen.cursor[screen.page];

    if(shown.has_cursor) c = (cursor_position){shown.cursor_column, shown.cursor_row};

    if(pointer.shown && column == pointer.column && row == pointer.row)
    {
        if(pointer.hardware)
            look |= LOOK_MOUSE;
        else
            look = (look & ~0xFFFFU) | (uint16_t)((cell & pointer.and_mask) ^ pointer.xor_mask);
    }

    if(screen.blink && (look & 0x8000))
    {
        look &= ~0x8000U;  // Blink bit: background colours 0 to 7 only.

        if(!screen.text_phase) look |= LOOK_HIDDEN;
    }

    if(column == c.column && row == c.row && (!screen.cursor_hidden || shown.has_cursor) && screen.cursor_phase)
        look |= LOOK_CURSOR;

    // ShowSounds's flash: the foreground and the background change places.
    if(screen.flash) look = (look & ~0xFF00U) | ((look & 0x0F00U) << 4) | ((look & 0xF000U) >> 4);

    return look;
}

/**
 * The colours of a monochrome attribute, as MDA showed them: black, normal or intense text, underlined text, and
 * reverse video. Returns whether the text is underlined.
 */
static bool mono_colors(uint8_t attribute, uint32_t *fg, uint32_t *bg)
{
    uint32_t text = screen.colors[attribute & 0x08 ? 15 : 7];

    *bg = screen.colors[0];
    *fg = text;

    if((attribute & 0x77) == 0x00)
        *fg = *bg;
    else if((attribute & 0x77) == 0x70)
    {
        *fg = screen.colors[0];
        *bg = screen.colors[7];
    }

    return (attribute & 0x07) == 0x01;
}

/**
 * A line of one half of a 16x16 glyph, in the mode's cell height: 8-line cells take two lines at a time. A pair without
 * a glyph shows as an empty box.
 */
static uint8_t wide_line(const uint8_t *wide, bool right, uint32_t line)
{
    uint32_t step = 16 / screen.cell_height;
    uint8_t  bits = 0;

    if(!wide)
    {
        if(line == 1 / step || line == screen.cell_height - 2 / step) return right ? 0xFC : 0x3F;

        return line > 1 / step && line < screen.cell_height - 2 / step ? (right ? 0x04 : 0x20) : 0;
    }

    for(uint32_t k = 0; k < step; k++) bits |= wide[(line * step + k) * 2 + (right ? 1 : 0)];

    return bits;
}

static void draw_cell(uint32_t column, uint32_t row, uint32_t look)
{
    uint32_t       pixels[CELL_DOTS * MAX_SCALE * 2];
    uint8_t        character = look & 0xFF;
    uint8_t        attribute = (look >> 8) & 0xFF;
    uint32_t       fg        = screen.colors[attribute & 0x0F];
    uint32_t       bg        = screen.colors[(attribute >> 4) & 0x0F];
    bool           underline = screen.mono && mono_colors(attribute, &fg, &bg);
    const uint8_t *glyph     = screen.font + character * screen.cell_height;
    const uint8_t *wide      = NULL;
    bool           half      = look & (LOOK_LEFT | LOOK_RIGHT);
    bool           right     = look & LOOK_RIGHT;
    uint32_t       x         = screen.origin_x + column * screen.cell_width;
    uint32_t       y         = screen.origin_y + row * screen.cell_height * screen.scale;
    uint32_t       width     = screen.cell_width;

    // VGA's ninth dot repeats the eighth in line-drawing characters, C0h to DFh, so that their lines meet, and in the
    // halves of a character of two bytes; it is the background in the others.
    bool line_graphics = half || (character >= 0xC0 && character <= 0xDF);

    // The cursor shape is given for 16-line cells.
    uint32_t cursor_from = screen.cursor_start * screen.cell_height / 16;
    uint32_t cursor_to   = screen.cursor_end * screen.cell_height / 16;

    // The mouse's hardware cursor gives scan lines of the cell as it is.
    uint32_t pointer_from = pointer.and_mask, pointer_to = pointer.xor_mask;

    if(half)
    {
        uint8_t partner = (uint8_t)(look >> 24);

        wide = right ? dbcs.glyph(partner, character) : dbcs.glyph(character, partner);
    }

    for(uint32_t line = 0; line < screen.cell_height; line++)
    {
        uint8_t  glyph_bits = half ? wide_line(wide, right, line) : glyph[line];
        uint32_t bits       = (uint32_t)glyph_bits << 1 | (line_graphics ? (glyph_bits & 1U) : 0U);

        // The underline, the cursor and the mouse's cursor take the cell's nine dots, as on VGA.
        if(look & LOOK_HIDDEN) bits = 0;

        if(underline && line == screen.cell_height - 1 && !(look & LOOK_HIDDEN)) bits = 0x1FF;

        if((look & LOOK_CURSOR) && line >= cursor_from && line <= cursor_to) bits = 0x1FF;

        if((look & LOOK_MOUSE) && line >= pointer_from && line <= pointer_to) bits ^= 0x1FF;

        for(uint32_t dot = 0, at = 0; dot < CELL_DOTS; dot++)
            for(uint32_t s = 0; s < screen.dots[dot]; s++) pixels[at++] = bits & (0x100U >> dot) ? fg : bg;

        for(uint32_t s = 0; s < screen.scale; s++)
            framebuffer_write_span(x, y + line * screen.scale + s, pixels, width);
    }
}

/**
 * A row with the overlays' cells in place of the screen's: a character of two bytes the overlay covers half of loses
 * its other half, which shows blank.
 */
static const uint16_t *overlay_row(uint32_t row, const uint16_t *under, uint16_t *out)
{
    const bool *covered = shown.covered + row * SCREEN_COLUMNS;
    bool        starts[SCREEN_COLUMNS + 1];

    for(uint32_t column = 0; column <= screen.columns; column++) starts[column] = false;

    for(uint32_t column = 0; column < screen.columns; column += starts[column] ? 2 : 1)
        starts[column] = pair_at(under, column);

    for(uint32_t column = 0; column < screen.columns; column++)
    {
        out[column] = covered[column] ? shown.cells[row * SCREEN_COLUMNS + column] : under[column];

        if(covered[column]) continue;

        bool left_of_covered  = column + 1 < screen.columns && covered[column + 1] && starts[column];
        bool right_of_covered = column > 0 && covered[column - 1] && starts[column - 1];

        if(left_of_covered || right_of_covered) out[column] = (uint16_t)((under[column] & 0xFF00) | ' ');
    }

    return out;
}

/** Lays the overlays out on the screen, the later ones over the earlier ones. */
static void place_overlays(void)
{
    base_memset(&shown, 0, sizeof(shown));

    for(uint32_t i = 0; i < SCREEN_OVERLAYS; i++)
    {
        uint32_t column = overlays[i].column, row = overlays[i].row;

        for(uint32_t k = 0; k < overlays[i].count && row < screen.rows; k++)
        {
            uint16_t cell = overlays[i].cells[k];
            bool     lead = dbcs.active && dbcs.lead[cell & 0xFF] && k + 1 < overlays[i].count;

            // A character of two bytes stays in one row, as the teletype keeps it.
            if(lead && column + 1 >= screen.columns)
            {
                shown.cells[row * SCREEN_COLUMNS + column]   = (uint16_t)((cell & 0xFF00) | ' ');
                shown.covered[row * SCREEN_COLUMNS + column] = true;
                shown.rows[row]                              = true;
                column                                       = 0;

                if(++row >= screen.rows) break;
            }

            shown.cells[row * SCREEN_COLUMNS + column]   = cell;
            shown.covered[row * SCREEN_COLUMNS + column] = true;
            shown.rows[row]                              = true;
            shown.any                                    = true;

            if(overlays[i].cursor == (int32_t)k)
            {
                shown.has_cursor    = true;
                shown.cursor_column = column;
                shown.cursor_row    = row;
            }

            if(++column >= screen.columns)
            {
                column = 0;
                row++;
            }
        }

        // A cursor just after the last cell.
        if(overlays[i].count && overlays[i].cursor == (int32_t)overlays[i].count && row < screen.rows)
        {
            shown.has_cursor    = true;
            shown.cursor_column = column;
            shown.cursor_row    = row;
        }
    }

    mark_dirty();
}

bool screen_set_overlay(uint32_t index, uint32_t column, uint32_t row, const uint16_t *cells_shown, uint32_t count,
                        int32_t cursor)
{
    if(column == SCREEN_AT_CURSOR)
    {
        column = screen.cursor[screen.page].column;
        row    = screen.cursor[screen.page].row;
    }

    if(index >= SCREEN_OVERLAYS || count > OVERLAY_CELLS || (count && (column >= screen.columns || row >= screen.rows)))
        return false;

    overlays[index].column = column;
    overlays[index].row    = row;
    overlays[index].count  = count;
    overlays[index].cursor = cursor;

    for(uint32_t k = 0; k < count; k++) overlays[index].cells[k] = cells_shown[k];

    place_overlays();

    return true;
}

/** The logo's pages, given back once it is gone. */
static void free_logo(void)
{
    uint64_t bytes = (uint64_t)boot_info->logo_width * boot_info->logo_height * sizeof(uint32_t);

    pmm_free(boot_info->logo_physical, (bytes + PAGE_SIZE - 1) / PAGE_SIZE);
}

/** Draws the logo centred on black, scaled down by averaging the pixels each one covers when it is too large. */
static void draw_logo(void)
{
    const uint32_t *pixels = phys_to_virt(boot_info->logo_physical);
    uint32_t        w = boot_info->logo_width, h = boot_info->logo_height;
    uint32_t        fw = framebuffer_width(), fh = framebuffer_height();
    uint32_t        most_w = fw * 2 / LOGO_WIDTH_PART, most_h = fh / LOGO_HEIGHT_PART;
    uint32_t        tw = w, th = h;

    if(tw > most_w)
    {
        th = (uint32_t)((uint64_t)th * most_w / tw);
        tw = most_w;
    }

    if(th > most_h)
    {
        tw = (uint32_t)((uint64_t)tw * most_h / th);
        th = most_h;
    }

    framebuffer_fill(0, 0, fw, fh, 0x000000);

    if(!tw || !th) return;

    uint32_t left = (fw - tw) / 2, top = (fh - th) / 2;

    for(uint32_t y = 0; y < th; y++)
    {
        uint32_t y0 = (uint32_t)((uint64_t)y * h / th), y1 = (uint32_t)((uint64_t)(y + 1) * h / th);

        if(y1 <= y0) y1 = y0 + 1;

        for(uint32_t x = 0; x < tw; x++)
        {
            uint32_t x0 = (uint32_t)((uint64_t)x * w / tw), x1 = (uint32_t)((uint64_t)(x + 1) * w / tw);
            uint64_t red = 0, green = 0, blue = 0, count = 0;

            if(x1 <= x0) x1 = x0 + 1;

            for(uint32_t sy = y0; sy < y1; sy++)
                for(uint32_t sx = x0; sx < x1; sx++, count++)
                {
                    uint32_t p = pixels[(uint64_t)sy * w + sx];

                    red += p >> 16 & 0xFF;
                    green += p >> 8 & 0xFF;
                    blue += p & 0xFF;
                }

            uint32_t rgb = (uint32_t)(red / count) << 16 | (uint32_t)(green / count) << 8 | (uint32_t)(blue / count);

            *framebuffer_pixel(left + x, top + y) = framebuffer_color(rgb);
        }
    }
}

bool screen_logo_shown(void) { return logo.shown && !logo.leaving; }

void screen_logo_hide(void)
{
    if(!logo.shown || logo.leaving) return;

    logo.leaving = true;
    mark_dirty();
}

void screen_flush(void)
{
    if(!screen.ready) return;

    screen.dirty = false;

    // Behind the logo the cells change unseen; once it leaves, everything is drawn again.
    if(logo.shown)
    {
        if(!logo.leaving) return;

        logo.shown   = false;
        logo.leaving = false;
        free_logo();

        if(graphics_active())
            graphics_invalidate();
        else
        {
            framebuffer_fill(0, 0, framebuffer_width(), framebuffer_height(), 0x000000);
            draw_border();

            for(uint32_t i = 0; i < PAGE_CELLS; i++) drawn[i] = NOT_DRAWN;
        }
    }

    if(graphics_active())
    {
        graphics_flush();
        return;
    }

    for(uint32_t row = 0; row < screen.rows; row++)
    {
        uint16_t        covered_row[SCREEN_COLUMNS];
        const uint16_t *cells_of_row = cells[screen.page] + row * SCREEN_COLUMNS;

        if(shown.rows[row]) cells_of_row = overlay_row(row, cells_of_row, covered_row);

        for(uint32_t column = 0; column < screen.columns;)
        {
            // A character of two bytes takes this cell and the next, reading the row from the left.
            uint32_t width = pair_at(cells_of_row, column) ? 2 : 1;

            for(uint32_t k = 0; k < width; k++)
            {
                uint32_t look = appearance(cells_of_row[column + k], column + k, row);
                uint32_t at   = row * SCREEN_COLUMNS + column + k;

                if(width == 2)
                    look |= (k ? LOOK_RIGHT : LOOK_LEFT) | (uint32_t)(cells_of_row[column + 1 - k] & 0xFF) << 24;

                if(drawn[at] == look) continue;

                draw_cell(column + k, row, look);
                drawn[at] = look;
            }

            column += width;
        }
    }
}

uint64_t screen_cells_physical(void) { return cells ? virt_to_phys(cells) : 0; }

uint64_t screen_cells_pages(void) { return CELL_PAGES; }

uint64_t screen_page_offset(void) { return (uint64_t)screen.page * PAGE_CELLS * sizeof(uint16_t); }

void screen_note_mapped(void)
{
    screen.mapped = true;
    screen_logo_hide();
}

void screen_set_pointer(bool shown, uint32_t column, uint32_t row, bool hardware, uint16_t and_mask, uint16_t xor_mask)
{
    if(pointer.shown == shown &&
       (!shown || (pointer.column == column && pointer.row == row && pointer.hardware == hardware &&
                   pointer.and_mask == and_mask && pointer.xor_mask == xor_mask)))
        return;

    pointer.shown    = shown;
    pointer.column   = column;
    pointer.row      = row;
    pointer.hardware = hardware;
    pointer.and_mask = and_mask;
    pointer.xor_mask = xor_mask;
    mark_dirty();
}