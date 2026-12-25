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
 * @file video.c
 * @brief The video syscalls: what the VGA BIOS (INT 10h) and VESA BIOS gave DOS programs.
 *
 * Text modes are the console's own cell grids: 40x25, 80x25 and its 43 and 50 row forms, and monochrome 80x25, each
 * with its pages and cursors. The services that work on the cursor, like teletype output and writing characters, use
 * the page shown, as programs almost always did.
 *
 * Graphics modes are surfaces the kernel scales onto the display (console/graphics.c): those of CGA, EGA and VGA,
 * the 256-colour VESA modes that fit on the display, and the display itself as DOS64_VIDEO_NATIVE. The character
 * services keep working in them, drawing glyphs into the pixels as the BIOS did, with one page.
 */

#include <base/string.h>

#include "console/graphics.h"
#include "console/screen.h"
#include "core/kernel.h"
#include "core/syscall.h"
#include "dev/framebuffer.h"
#include "dev/refresh.h"
#include "proc/process.h"
#include "proc/syscalls.h"
#include "proc/umem.h"

#define KIND_TEXT   0
#define KIND_MONO   1
#define KIND_PIXELS 2
#define KIND_NATIVE 3

typedef struct
{
    uint16_t number;
    uint8_t  kind;
    uint8_t  bits;
    uint16_t width;  ///< Pixels, or columns.
    uint16_t height;
    uint8_t  palette[4];  ///< The first palette registers of CGA modes, or zeros for the defaults.
} video_mode;

/** Every mode, in the order NEXT_MODE lists them. */
static const video_mode modes[] = {
    {   DOS64_VIDEO_TEXT_40X25,   KIND_TEXT,  4,   40,   25,                      {0}},
    {   DOS64_VIDEO_TEXT_80X25,   KIND_TEXT,  4,   80,   25,                      {0}},
    {  DOS64_VIDEO_CGA_320X200, KIND_PIXELS,  2,  320,  200, {0x00, 0x3B, 0x3D, 0x3F}},
    {                     0x05, KIND_PIXELS,  2,  320,  200, {0x00, 0x3B, 0x3C, 0x3F}},
    {  DOS64_VIDEO_CGA_640X200, KIND_PIXELS,  1,  640,  200,             {0x00, 0x3F}},
    {    DOS64_VIDEO_TEXT_MONO,   KIND_MONO,  1,   80,   25,                      {0}},
    {  DOS64_VIDEO_EGA_320X200, KIND_PIXELS,  4,  320,  200,                      {0}},
    {  DOS64_VIDEO_EGA_640X200, KIND_PIXELS,  4,  640,  200,                      {0}},
    {  DOS64_VIDEO_EGA_640X350, KIND_PIXELS,  4,  640,  350,                      {0}},
    {DOS64_VIDEO_VGA_640X480X2, KIND_PIXELS,  1,  640,  480,             {0x00, 0x3F}},
    {  DOS64_VIDEO_VGA_640X480, KIND_PIXELS,  4,  640,  480,                      {0}},
    {  DOS64_VIDEO_VGA_320X200, KIND_PIXELS,  8,  320,  200,                      {0}},
    {                    0x100, KIND_PIXELS,  8,  640,  400,                      {0}},
    { DOS64_VIDEO_VESA_640X480, KIND_PIXELS,  8,  640,  480,                      {0}},
    {                    0x103, KIND_PIXELS,  8,  800,  600,                      {0}},
    {                    0x105, KIND_PIXELS,  8, 1024,  768,                      {0}},
    {                    0x107, KIND_PIXELS,  8, 1280, 1024,                      {0}},
    {       DOS64_VIDEO_NATIVE, KIND_NATIVE, 32,    0,    0,                      {0}},
};

#define MODE_COUNT (sizeof(modes) / sizeof(modes[0]))

static const video_mode *mode = &modes[1];

/** Whether a mode can be set on this display. */
static bool available(const video_mode *m)
{
    if(m->kind == KIND_NATIVE) return framebuffer_available();

    return m->kind != KIND_PIXELS || graphics_fits(m->width, m->height);
}

/** The mode with a number; 0 and 2 are the black and white forms of 1 and 3. NULL for none or one that cannot be set.
 */
static const video_mode *find_mode(uint64_t number)
{
    if(number == 0 || number == 2) number++;

    for(size_t i = 0; i < MODE_COUNT; i++)
        if(modes[i].number == number) return available(&modes[i]) ? &modes[i] : NULL;

    return NULL;
}

static bool graphic(void) { return mode->kind >= KIND_PIXELS; }

static void describe(const video_mode *m, dos64_video_mode *out)
{
    base_memset(out, 0, sizeof(*out));
    out->number         = m->number;
    out->bits_per_pixel = m->bits;
    out->pages          = 1;

    if(m->kind <= KIND_MONO)
    {
        out->columns     = m->width;
        out->rows        = m == mode ? (uint16_t)screen_rows() : 25;
        out->width       = out->columns;
        out->height      = out->rows;
        out->pages       = out->rows == 25 ? SCREEN_PAGES : SCREEN_PAGES / 2;
        out->font_height = out->rows == 25 ? 16 : 8;
        out->colours     = m->kind == KIND_MONO ? 2 : 16;
        return;
    }

    out->graphics    = 1;
    out->native      = m->kind == KIND_NATIVE;
    out->width       = out->native ? (uint16_t)framebuffer_width() : m->width;
    out->height      = out->native ? (uint16_t)framebuffer_height() : m->height;
    out->font_height = out->height == 200 ? 8 : out->height == 350 ? 14 : 16;
    out->columns     = out->width / 8;
    out->rows        = out->height / out->font_height;
    out->colours     = out->native ? 1U << 24 : 1U << m->bits;
}

static int64_t sys_get_mode(syscall_frame *frame)
{
    dos64_video_mode out;

    describe(mode, &out);

    return user_write((void *)SYSCALL_ARG0(frame), &out, sizeof(out));
}

/** Sets a mode, with its default colours unless @p keep_colours. */
static bool set_mode(const video_mode *m, bool clear, bool keep_colours)
{
    if(m->kind <= KIND_MONO)
    {
        graphics_leave();

        if(!screen_set_mode(m->width, 25, m->kind == KIND_MONO, clear)) return false;

        if(!keep_colours) screen_reset_colors();
    }
    else
    {
        if(!graphics_enter(m->width, m->height, m->bits)) return false;

        if(!keep_colours && m->bits == 8)
            screen_reset_colors_256();
        else if(!keep_colours)
        {
            uint8_t registers[16], border;

            screen_reset_colors();
            screen_get_palette(registers, &border);

            for(int i = 0; i < 4; i++)
                if(m->palette[i]) registers[i] = m->palette[i];

            screen_set_palette(registers, border);
        }
    }

    mode = m;

    return true;
}

static int64_t sys_set_mode(syscall_frame *frame)
{
    const video_mode *m = find_mode(SYSCALL_ARG0(frame));

    if(!m) return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);

    return set_mode(m, !(SYSCALL_ARG1(frame) & DOS64_VIDEO_KEEP), false) ? 0 : SYSCALL_ERROR(DOS64_E_NO_MEMORY);
}

static int64_t sys_mode_info(syscall_frame *frame)
{
    const video_mode *m = find_mode(SYSCALL_ARG0(frame));
    dos64_video_mode  out;

    if(!m) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    describe(m, &out);

    return user_write((void *)SYSCALL_ARG1(frame), &out, sizeof(out));
}

static int64_t sys_next_mode(syscall_frame *frame)
{
    int64_t after = (int64_t)SYSCALL_ARG0(frame);

    for(size_t i = 0; i < MODE_COUNT; i++)
        if((after < 0 || modes[i].number > after) && available(&modes[i])) return modes[i].number;

    return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
}

static int64_t sys_text_rows(syscall_frame *frame)
{
    if(mode->number != DOS64_VIDEO_TEXT_80X25) return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);

    return screen_set_rows((uint32_t)SYSCALL_ARG0(frame)) ? 0 : SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
}

/// The character services, on the text screen or drawn into the graphics mode.

static uint32_t columns(void) { return graphic() ? graphics_columns() : screen_columns(); }

static uint32_t rows(void) { return graphic() ? graphics_rows() : screen_rows(); }

static uint32_t pages(void) { return graphic() ? 1 : screen_pages(); }

static void get_cursor(uint32_t *column, uint32_t *row)
{
    if(graphic())
        graphics_get_cursor(column, row);
    else
        screen_get_cursor(column, row);
}

static void set_cursor(uint32_t column, uint32_t row)
{
    if(graphic())
        graphics_set_cursor(column, row);
    else
        screen_set_cursor(column, row);
}

static uint16_t get_cell(uint32_t column, uint32_t row)
{ return graphic() ? graphics_read_char(column, row) : screen_get(column, row); }

/** Writes a cell; in graphics modes the attribute is the colour, combined with what is there when bit 7 is set. */
static void put_cell(uint32_t column, uint32_t row, uint8_t character, uint8_t attribute)
{
    if(!graphic())
        screen_put(column, row, character, attribute);
    else if(graphics_bits() < 8)
        graphics_draw_char(column, row, character, attribute & 0x7F, attribute & 0x80);
    else
        graphics_draw_char(column, row, character, attribute, false);
}

static int64_t sys_set_cursor(syscall_frame *frame)
{
    uint64_t page = SYSCALL_ARG2(frame);

    if(page >= pages()) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(graphic())
        graphics_set_cursor((uint32_t)SYSCALL_ARG1(frame), (uint32_t)SYSCALL_ARG0(frame));
    else
        screen_set_cursor_page((uint32_t)page, (uint32_t)SYSCALL_ARG1(frame), (uint32_t)SYSCALL_ARG0(frame));

    return 0;
}

static int64_t sys_get_cursor(syscall_frame *frame)
{
    uint32_t column, row;
    uint8_t  start, end;
    uint64_t page = SYSCALL_ARG0(frame);

    if(page >= pages()) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(graphic())
        graphics_get_cursor(&column, &row);
    else
        screen_get_cursor_page((uint32_t)page, &column, &row);

    screen_get_cursor_shape(&start, &end);
    frame->rdx = (uint64_t)start << 8 | end;

    return (int64_t)(row << 8 | column);
}

static int64_t sys_cursor_shape(syscall_frame *frame)
{
    screen_set_cursor_shape((uint8_t)((SYSCALL_ARG0(frame) & 0x1F) | (SYSCALL_ARG2(frame) ? 0x20 : 0)),
                            (uint8_t)SYSCALL_ARG1(frame));

    return 0;
}

static int64_t sys_set_page(syscall_frame *frame)
{
    uint64_t page = SYSCALL_ARG0(frame);

    if(graphic()) return page == 0 ? 0 : SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    return screen_set_page((uint32_t)page) ? 0 : SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
}

static int64_t sys_scroll(syscall_frame *frame)
{
    dos64_rect r;
    int64_t    status = user_read(&r, (const void *)SYSCALL_ARG0(frame), sizeof(r));
    int        lines  = (int)(int64_t)SYSCALL_ARG1(frame);
    uint8_t    fill   = (uint8_t)SYSCALL_ARG2(frame);

    if(status < 0) return status;

    if(graphic())
        graphics_scroll(r.left, r.top, r.right, r.bottom, lines, fill);
    else
        screen_scroll(r.left, r.top, r.right, r.bottom, lines, fill);

    return 0;
}

/** Steps through cells from a position, row after row; false past the last one. */
static bool next_cell(uint32_t *column, uint32_t *row)
{
    if(++*column < columns()) return true;

    *column = 0;

    return ++*row < rows();
}

static int64_t sys_read_cells(syscall_frame *frame)
{
    uint32_t  row = (uint32_t)SYSCALL_ARG0(frame), column = (uint32_t)SYSCALL_ARG1(frame);
    uint16_t *out   = (uint16_t *)SYSCALL_ARG2(frame);
    uint64_t  count = SYSCALL_ARG3(frame), done = 0;

    if(!user_access(out, count * sizeof(uint16_t), true)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    if(row >= rows() || column >= columns()) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    do out[done++] = get_cell(column, row);
    while(done < count && next_cell(&column, &row));

    return (int64_t)done;
}

static int64_t sys_write_cells(syscall_frame *frame)
{
    uint32_t        row = (uint32_t)SYSCALL_ARG0(frame), column = (uint32_t)SYSCALL_ARG1(frame);
    const uint16_t *in    = (const uint16_t *)SYSCALL_ARG2(frame);
    uint64_t        count = SYSCALL_ARG3(frame), done = 0;

    if(!user_access(in, count * sizeof(uint16_t), false)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    if(row >= rows() || column >= columns()) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(!count) return 0;

    // A program that draws its screen cell by cell, as a text-mode user interface does, wants it seen, as one that
    // sets a mode: the start-up logo goes (D271), even when it only asks whether a key waits.
    screen_logo_hide();

    do
    {
        put_cell(column, row, (uint8_t)in[done], (uint8_t)(in[done] >> 8));
        done++;
    } while(done < count && next_cell(&column, &row));

    return (int64_t)done;
}

static int64_t sys_write_char(syscall_frame *frame)
{
    uint32_t column, row;
    int64_t  attribute = (int64_t)SYSCALL_ARG1(frame);
    uint64_t count = SYSCALL_ARG2(frame), done = 0;

    get_cursor(&column, &row);

    if(!count) return 0;

    do
    {
        // Graphics modes keep no attributes: there, keeping it means white.
        uint8_t keep = graphic() ? 0x0F : (uint8_t)(screen_get(column, row) >> 8);

        put_cell(column, row, (uint8_t)SYSCALL_ARG0(frame), attribute < 0 ? keep : (uint8_t)attribute);
        done++;
    } while(done < count && next_cell(&column, &row));

    return (int64_t)done;
}

/**
 * Writes a character as the BIOS teletype did. Printable ones keep the cell's attribute in text modes unless
 * @p attribute is set; in graphics modes they are drawn in @p attribute.
 */
static void teletype(uint8_t c, int attribute)
{
    uint32_t column, row;

    if(graphic())
    {
        graphics_teletype(c, (uint8_t)attribute);
        return;
    }

    if(c == '\r' || c == '\n' || c == '\b' || c == '\a')
    {
        char text = (char)c;

        screen_write(&text, 1);
        return;
    }

    screen_get_cursor(&column, &row);
    screen_put(column, row, c, attribute < 0 ? (uint8_t)(screen_get(column, row) >> 8) : (uint8_t)attribute);

    if(++column < screen_columns())
        screen_set_cursor(column, row);
    else
    {
        // Past the end of the line: as a carriage return and a line feed.
        screen_write("\r\n", 2);
    }
}

static int64_t sys_teletype(syscall_frame *frame)
{
    teletype((uint8_t)SYSCALL_ARG0(frame), graphic() ? (int)(uint8_t)SYSCALL_ARG1(frame) : -1);

    return 0;
}

static int64_t sys_write_string(syscall_frame *frame)
{
    uint32_t       row = (uint32_t)SYSCALL_ARG0(frame), column = (uint32_t)SYSCALL_ARG1(frame);
    const uint8_t *text      = (const uint8_t *)SYSCALL_ARG2(frame);
    uint64_t       length    = SYSCALL_ARG3(frame);
    uint8_t        attribute = (uint8_t)SYSCALL_ARG4(frame);
    uint64_t       flags     = SYSCALL_ARG5(frame);
    bool           pairs     = flags & DOS64_STRING_ATTRIBUTES;
    uint32_t       saved_column, saved_row;

    if(!user_access(text, length * (pairs ? 2 : 1), false)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    get_cursor(&saved_column, &saved_row);
    set_cursor(column, row);

    for(uint64_t i = 0; i < length; i++) teletype(text[pairs ? 2 * i : i], pairs ? text[2 * i + 1] : attribute);

    if(!(flags & DOS64_STRING_MOVE_CURSOR)) set_cursor(saved_column, saved_row);

    return 0;
}

/// Pixels and the screen's memory.

static int64_t sys_set_pixel(syscall_frame *frame)
{
    if(!graphic()) return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);

    graphics_set_pixel((uint32_t)SYSCALL_ARG0(frame), (uint32_t)SYSCALL_ARG1(frame), (uint32_t)SYSCALL_ARG2(frame),
                       SYSCALL_ARG3(frame) & DOS64_PIXEL_XOR);

    return 0;
}

static int64_t sys_get_pixel(syscall_frame *frame)
{
    uint64_t x = SYSCALL_ARG0(frame), y = SYSCALL_ARG1(frame);

    if(!graphic()) return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);
    if(x >= graphics_width() || y >= graphics_height()) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    return graphics_get_pixel((uint32_t)x, (uint32_t)y);
}

static int64_t sys_map(syscall_frame *frame)
{
    process        *p = process_current();
    dos64_video_map out;
    uint64_t        physical, count, offset = 0;
    unsigned        flags = UMEM_WRITE;

    if(!p) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    base_memset(&out, 0, sizeof(out));

    if(graphic())
    {
        physical           = graphics_physical();
        count              = graphics_pages();
        out.pitch          = graphics_pitch();
        out.width          = (uint16_t)graphics_width();
        out.height         = (uint16_t)graphics_height();
        out.bits_per_pixel = (uint8_t)graphics_bits();

        if(graphics_native())
        {
            flags |= UMEM_WRITE_COMBINING;
            framebuffer_shifts(&out.red_shift, &out.green_shift, &out.blue_shift);
        }
    }
    else
    {
        physical           = screen_cells_physical();
        count              = screen_cells_pages();
        offset             = screen_page_offset();
        out.pitch          = SCREEN_COLUMNS * sizeof(uint16_t);
        out.width          = (uint16_t)screen_columns();
        out.height         = (uint16_t)screen_rows();
        out.bits_per_pixel = 16;
    }

    uint64_t address = umem_map_physical(physical, count, p->id, flags);

    if(!address) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    if(!graphic()) screen_note_mapped();

    out.address = (void *)(address + offset);

    return user_write((void *)SYSCALL_ARG0(frame), &out, sizeof(out));
}

static int64_t sys_present(syscall_frame *frame)
{
    (void)frame;
    screen_flush();

    return 0;
}

static int64_t sys_wait_retrace(syscall_frame *frame)
{
    (void)frame;
    refresh_wait();

    return 0;
}

static int64_t sys_refresh(syscall_frame *frame)
{
    frame->rdx = refresh_source();

    return refresh_millihertz();
}

static int64_t sys_set_dac(syscall_frame *frame)
{
    uint64_t first = SYSCALL_ARG0(frame), count = SYSCALL_ARG1(frame);
    uint8_t  rgb[256 * 3];

    if(first > 255 || count > 256 - first) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    int64_t result = user_read(rgb, (const void *)SYSCALL_ARG2(frame), count * 3);

    if(result < 0) return result;

    screen_set_dac((uint32_t)first, (uint32_t)count, rgb);

    return 0;
}

static int64_t sys_get_dac(syscall_frame *frame)
{
    uint64_t first = SYSCALL_ARG0(frame), count = SYSCALL_ARG1(frame);
    uint8_t  rgb[256 * 3];

    if(first > 255 || count > 256 - first) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    screen_get_dac((uint32_t)first, (uint32_t)count, rgb);

    return user_write((void *)SYSCALL_ARG2(frame), rgb, count * 3);
}

static int64_t sys_set_palette(syscall_frame *frame)
{
    uint8_t registers[17];
    int64_t result = user_read(registers, (const void *)SYSCALL_ARG0(frame), sizeof(registers));

    if(result < 0) return result;

    screen_set_palette(registers, registers[16]);

    return 0;
}

static int64_t sys_get_palette(syscall_frame *frame)
{
    uint8_t registers[17];

    screen_get_palette(registers, &registers[16]);

    return user_write((void *)SYSCALL_ARG0(frame), registers, sizeof(registers));
}

static int64_t sys_edid(syscall_frame *frame)
{
    uint64_t size = SYSCALL_ARG1(frame), have = boot_info->edid_size;

    if(size > have) size = have;

    int64_t written = size ? user_write((void *)SYSCALL_ARG0(frame), boot_info->edid, size) : 0;

    if(written < 0) return written;

    return (int64_t)have;
}

static int64_t sys_blink(syscall_frame *frame)
{
    screen_set_blink(SYSCALL_ARG0(frame) != 0);

    return 0;
}

static int64_t sys_load_font(syscall_frame *frame)
{
    uint64_t       height = SYSCALL_ARG0(frame), first = SYSCALL_ARG1(frame), count = SYSCALL_ARG2(frame);
    static uint8_t bitmaps[256 * 16];  // Kept off the kernel stack.

    if(height == 0 || height > screen_font_height() || first > 255 || count > 256 - first)
        return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    int64_t result = user_read(bitmaps, (const void *)SYSCALL_ARG3(frame), count * height);

    if(result < 0) return result;

    screen_load_font((uint32_t)height, (uint32_t)first, (uint32_t)count, bitmaps);

    return 0;
}

static int64_t sys_get_font(syscall_frame *frame)
{
    uint64_t       height = SYSCALL_ARG0(frame);
    static uint8_t bitmaps[256 * 16];  // Kept off the kernel stack.

    if(!screen_get_font((uint32_t)height, bitmaps)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    return user_write((void *)SYSCALL_ARG1(frame), bitmaps, 256 * height);
}

/** The layout of dos64_video_state: the mode number, then what the screen keeps. */
typedef struct
{
    uint32_t magic;
    uint16_t mode;
    uint8_t  screen[];
} saved_video;

#define SAVED_MAGIC 0x4F444956U  ///< "VIDO".

static int64_t sys_state(syscall_frame *frame)
{
    static dos64_video_state state;  // Too big for the kernel stack; calls do not run at the same time.
    saved_video             *saved = (saved_video *)state.data;
    void                    *user  = (void *)SYSCALL_ARG0(frame);

    if(sizeof(saved_video) + screen_state_size() > sizeof(state)) return SYSCALL_ERROR(DOS64_E_GENERAL_FAILURE);

    if(SYSCALL_ARG1(frame))
    {
        base_memset(&state, 0, sizeof(state));
        saved->magic = SAVED_MAGIC;
        saved->mode  = mode->number;
        screen_save_state(saved->screen);

        return user_write(user, &state, sizeof(state));
    }

    int64_t result = user_read(&state, user, sizeof(state));

    if(result < 0) return result;
    const video_mode *m = saved->magic == SAVED_MAGIC ? find_mode(saved->mode) : NULL;

    if(!m) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
    if(m->kind <= KIND_MONO) graphics_leave();
    if(!screen_restore_state(saved->screen)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    // A graphics mode is set again, with a clear surface, unless it is the one there is.
    if(m->kind >= KIND_PIXELS && m != mode && !set_mode(m, true, true)) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    mode = m;

    return 0;
}

void video_syscalls_init(void)
{
    syscall_register(DOS64_SYS_VIDEO_GET_MODE, sys_get_mode);
    syscall_register(DOS64_SYS_VIDEO_SET_MODE, sys_set_mode);
    syscall_register(DOS64_SYS_VIDEO_MODE_INFO, sys_mode_info);
    syscall_register(DOS64_SYS_VIDEO_NEXT_MODE, sys_next_mode);
    syscall_register(DOS64_SYS_VIDEO_TEXT_ROWS, sys_text_rows);
    syscall_register(DOS64_SYS_VIDEO_SET_CURSOR, sys_set_cursor);
    syscall_register(DOS64_SYS_VIDEO_GET_CURSOR, sys_get_cursor);
    syscall_register(DOS64_SYS_VIDEO_CURSOR_SHAPE, sys_cursor_shape);
    syscall_register(DOS64_SYS_VIDEO_SET_PAGE, sys_set_page);
    syscall_register(DOS64_SYS_VIDEO_SCROLL, sys_scroll);
    syscall_register(DOS64_SYS_VIDEO_READ_CELLS, sys_read_cells);
    syscall_register(DOS64_SYS_VIDEO_WRITE_CELLS, sys_write_cells);
    syscall_register(DOS64_SYS_VIDEO_WRITE_CHAR, sys_write_char);
    syscall_register(DOS64_SYS_VIDEO_TELETYPE, sys_teletype);
    syscall_register(DOS64_SYS_VIDEO_WRITE_STRING, sys_write_string);
    syscall_register(DOS64_SYS_VIDEO_SET_DAC, sys_set_dac);
    syscall_register(DOS64_SYS_VIDEO_GET_DAC, sys_get_dac);
    syscall_register(DOS64_SYS_VIDEO_SET_PALETTE, sys_set_palette);
    syscall_register(DOS64_SYS_VIDEO_GET_PALETTE, sys_get_palette);
    syscall_register(DOS64_SYS_VIDEO_EDID, sys_edid);
    syscall_register(DOS64_SYS_VIDEO_BLINK, sys_blink);
    syscall_register(DOS64_SYS_VIDEO_LOAD_FONT, sys_load_font);
    syscall_register(DOS64_SYS_VIDEO_GET_FONT, sys_get_font);
    syscall_register(DOS64_SYS_VIDEO_STATE, sys_state);
    syscall_register(DOS64_SYS_VIDEO_SET_PIXEL, sys_set_pixel);
    syscall_register(DOS64_SYS_VIDEO_GET_PIXEL, sys_get_pixel);
    syscall_register(DOS64_SYS_VIDEO_MAP, sys_map);
    syscall_register(DOS64_SYS_VIDEO_PRESENT, sys_present);
    syscall_register(DOS64_SYS_VIDEO_WAIT_RETRACE, sys_wait_retrace);
    syscall_register(DOS64_SYS_VIDEO_REFRESH, sys_refresh);
}