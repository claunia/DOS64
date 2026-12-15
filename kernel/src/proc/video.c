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
 */

#include <base/string.h>

#include "console/screen.h"
#include "core/syscall.h"
#include "proc/syscalls.h"

/** The text modes, in the order NEXT_MODE lists them. */
static const uint16_t text_modes[] = {DOS64_VIDEO_TEXT_40X25, DOS64_VIDEO_TEXT_80X25, DOS64_VIDEO_TEXT_MONO};

static uint16_t mode = DOS64_VIDEO_TEXT_80X25;

/** The canonical number of a text mode: 0 and 2 are the black and white forms of 1 and 3. */
static int text_mode(uint64_t number)
{
    switch(number)
    {
        case 0:
        case DOS64_VIDEO_TEXT_40X25:
            return DOS64_VIDEO_TEXT_40X25;
        case 2:
        case DOS64_VIDEO_TEXT_80X25:
            return DOS64_VIDEO_TEXT_80X25;
        case DOS64_VIDEO_TEXT_MONO:
            return DOS64_VIDEO_TEXT_MONO;
        default:
            return -1;
    }
}

static void describe(int number, dos64_video_mode *out)
{
    bool forty = number == DOS64_VIDEO_TEXT_40X25;
    bool now   = number == text_mode(mode);

    base_memset(out, 0, sizeof(*out));
    out->number         = (uint16_t)number;
    out->bits_per_pixel = 4;
    out->columns        = forty ? 40 : 80;
    out->rows           = now ? (uint16_t)screen_rows() : 25;
    out->width          = out->columns;
    out->height         = out->rows;
    out->pages          = out->rows == 25 ? SCREEN_PAGES : SCREEN_PAGES / 2;
    out->font_height    = out->rows == 25 ? 16 : 8;
    out->colours        = number == DOS64_VIDEO_TEXT_MONO ? 2 : 16;
}

static int64_t sys_get_mode(syscall_frame *frame)
{
    dos64_video_mode out;

    describe(mode, &out);

    return user_write((void *)SYSCALL_ARG0(frame), &out, sizeof(out));
}

static int64_t sys_set_mode(syscall_frame *frame)
{
    int number = text_mode(SYSCALL_ARG0(frame));

    // The graphics modes come with their own task.
    if(number < 0) return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);

    bool clear = !(SYSCALL_ARG1(frame) & DOS64_VIDEO_KEEP);

    if(!screen_set_mode(number == DOS64_VIDEO_TEXT_40X25 ? 40 : 80, 25, number == DOS64_VIDEO_TEXT_MONO, clear))
        return SYSCALL_ERROR(DOS64_E_GENERAL_FAILURE);

    screen_reset_colors();

    mode = (uint16_t)number;

    return 0;
}

static int64_t sys_mode_info(syscall_frame *frame)
{
    int              number = text_mode(SYSCALL_ARG0(frame));
    dos64_video_mode out;

    if(number < 0) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    describe(number, &out);

    return user_write((void *)SYSCALL_ARG1(frame), &out, sizeof(out));
}

static int64_t sys_next_mode(syscall_frame *frame)
{
    int64_t after = (int64_t)SYSCALL_ARG0(frame);
    size_t  count = sizeof(text_modes) / sizeof(text_modes[0]);

    for(size_t i = 0; i < count; i++)
        if(after < 0 || text_modes[i] > after) return text_modes[i];

    return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
}

static int64_t sys_text_rows(syscall_frame *frame)
{
    if(mode != DOS64_VIDEO_TEXT_80X25) return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);

    return screen_set_rows((uint32_t)SYSCALL_ARG0(frame)) ? 0 : SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
}

static int64_t sys_set_cursor(syscall_frame *frame)
{
    uint64_t page = SYSCALL_ARG2(frame);

    if(page >= screen_pages()) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    screen_set_cursor_page((uint32_t)page, (uint32_t)SYSCALL_ARG1(frame), (uint32_t)SYSCALL_ARG0(frame));

    return 0;
}

static int64_t sys_get_cursor(syscall_frame *frame)
{
    uint32_t column, row;
    uint8_t  start, end;
    uint64_t page = SYSCALL_ARG0(frame);

    if(page >= screen_pages()) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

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
{ return screen_set_page((uint32_t)SYSCALL_ARG0(frame)) ? 0 : SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER); }

static int64_t sys_scroll(syscall_frame *frame)
{
    dos64_rect r;
    int64_t    status = user_read(&r, (const void *)SYSCALL_ARG0(frame), sizeof(r));

    if(status < 0) return status;

    screen_scroll(r.left, r.top, r.right, r.bottom, (int)(int64_t)SYSCALL_ARG1(frame), (uint8_t)SYSCALL_ARG2(frame));

    return 0;
}

/** Steps through cells from a position, row after row; false past the last one. */
static bool next_cell(uint32_t *column, uint32_t *row)
{
    if(++*column < screen_columns()) return true;

    *column = 0;

    return ++*row < screen_rows();
}

static int64_t sys_read_cells(syscall_frame *frame)
{
    uint32_t  row = (uint32_t)SYSCALL_ARG0(frame), column = (uint32_t)SYSCALL_ARG1(frame);
    uint16_t *out   = (uint16_t *)SYSCALL_ARG2(frame);
    uint64_t  count = SYSCALL_ARG3(frame), done = 0;

    if(!user_access(out, count * sizeof(uint16_t), true)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    if(row >= screen_rows() || column >= screen_columns()) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    do out[done++] = screen_get(column, row);
    while(done < count && next_cell(&column, &row));

    return (int64_t)done;
}

static int64_t sys_write_cells(syscall_frame *frame)
{
    uint32_t        row = (uint32_t)SYSCALL_ARG0(frame), column = (uint32_t)SYSCALL_ARG1(frame);
    const uint16_t *in    = (const uint16_t *)SYSCALL_ARG2(frame);
    uint64_t        count = SYSCALL_ARG3(frame), done = 0;

    if(!user_access(in, count * sizeof(uint16_t), false)) return SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    if(row >= screen_rows() || column >= screen_columns()) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(!count) return 0;

    do
    {
        screen_put(column, row, (uint8_t)in[done], (uint8_t)(in[done] >> 8));
        done++;
    } while(done < count && next_cell(&column, &row));

    return (int64_t)done;
}

static int64_t sys_write_char(syscall_frame *frame)
{
    uint32_t column, row;
    int64_t  attribute = (int64_t)SYSCALL_ARG1(frame);
    uint64_t count = SYSCALL_ARG2(frame), done = 0;

    screen_get_cursor(&column, &row);

    if(!count) return 0;

    do
    {
        uint8_t keep = (uint8_t)(screen_get(column, row) >> 8);

        screen_put(column, row, (uint8_t)SYSCALL_ARG0(frame), attribute < 0 ? keep : (uint8_t)attribute);
        done++;
    } while(done < count && next_cell(&column, &row));

    return (int64_t)done;
}

/** Writes a character as the BIOS teletype did; printable ones keep the cell's attribute unless @p attribute is set. */
static void teletype(uint8_t c, int attribute)
{
    uint32_t column, row;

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
    teletype((uint8_t)SYSCALL_ARG0(frame), -1);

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

    screen_get_cursor(&saved_column, &saved_row);
    screen_set_cursor(column, row);

    for(uint64_t i = 0; i < length; i++) teletype(text[pairs ? 2 * i : i], pairs ? text[2 * i + 1] : attribute);

    if(!(flags & DOS64_STRING_MOVE_CURSOR)) screen_set_cursor(saved_column, saved_row);

    return 0;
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
        saved->mode  = mode;
        screen_save_state(saved->screen);

        return user_write(user, &state, sizeof(state));
    }

    int64_t result = user_read(&state, user, sizeof(state));

    if(result < 0) return result;
    if(saved->magic != SAVED_MAGIC || text_mode(saved->mode) < 0 || !screen_restore_state(saved->screen))
        return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    mode = saved->mode;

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
    syscall_register(DOS64_SYS_VIDEO_BLINK, sys_blink);
    syscall_register(DOS64_SYS_VIDEO_LOAD_FONT, sys_load_font);
    syscall_register(DOS64_SYS_VIDEO_GET_FONT, sys_get_font);
    syscall_register(DOS64_SYS_VIDEO_STATE, sys_state);
}