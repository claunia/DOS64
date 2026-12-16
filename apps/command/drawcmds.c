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
 * @file drawcmds.c
 * @brief COMMAND.COM's screen commands: DRAWBOX, DRAWHLINE, DRAWVLINE, SCREEN, SCRPUT and VSCRPUT.
 *
 * They write the text screen's cells directly. Rows and columns count from 0; 999 centres, and SCREEN, SCRPUT and
 * VSCRPUT take +n and -n from the cursor. Boxes and lines are worked out in code page 437's line drawing characters
 * and written in the active code page's, the nearest it has where it lacks one, so that code page 850, which has no
 * mixed single and double lines, does not show letters in their place.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <dos64/dos64.h>
#include <nls/codepage.h>
#include <shell/boxes.h>
#include <shell/colors.h>

#include "command.h"

static unsigned columns, rows;

static uint16_t cell_at(int row, int column)
{
    uint16_t cell = 0;

    if(row >= 0 && column >= 0 && (unsigned)row < rows && (unsigned)column < columns)
        dos64_video_read_cells((unsigned)row, (unsigned)column, &cell, 1);

    return cell;
}

static void put_cell(int row, int column, unsigned char character, unsigned char attribute)
{
    uint16_t cell = (uint16_t)(character | attribute << 8);

    if(row >= 0 && column >= 0 && (unsigned)row < rows && (unsigned)column < columns)
        dos64_video_write_cells((unsigned)row, (unsigned)column, &cell, 1);
}

/** The console's code page; NULL for 437, whose line drawing characters need no change. */
static const nls_codepage *screen_codepage(void)
{
    int64_t active = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);

    return active > 0 && active != 437 ? nls_codepage_find((uint16_t)active) : NULL;
}

/** Whether a code page has one of code page 437's characters, and which byte it is there. */
static bool in_codepage(const nls_codepage *codepage, unsigned char character, uint8_t *byte)
{ return nls_unicode_to_byte(codepage, nls_byte_to_unicode(nls_codepage_find(437), character), byte); }

static bool has_box(unsigned char character, void *context)
{
    uint8_t byte;

    return in_codepage(context, character, &byte);
}

/** Puts a line drawing character of code page 437 in the active code page. */
static void put_box(int row, int column, unsigned char character, unsigned char attribute)
{
    const nls_codepage *codepage = character >= 0x80 ? screen_codepage() : NULL;
    uint8_t             byte;

    if(codepage)
    {
        unsigned char nearest = shell_box_nearest(character, has_box, (void *)codepage);

        character = nearest && in_codepage(codepage, nearest, &byte) ? byte : '+';
    }

    put_cell(row, column, character, attribute);
}

/** The character in a cell as code page 437's, for joining lines; 0 when the code page's has none there. */
static unsigned char box_at(int row, int column)
{
    unsigned char       character = (unsigned char)(cell_at(row, column) & 0xFF);
    const nls_codepage *codepage  = character >= 0x80 ? screen_codepage() : NULL;
    uint8_t             byte;

    if(!codepage) return character;

    return nls_unicode_to_byte(nls_codepage_find(437), nls_byte_to_unicode(codepage, character), &byte) ? byte : 0;
}

static const char *skip_blanks(const char *text)
{
    while(*text == ' ' || *text == '\t') text++;

    return text;
}

/** A number at @p *text, moving past it and the blanks after; @p relative is set for +n and -n. */
static bool number(const char **text, long *value, bool *relative)
{
    const char *p = skip_blanks(*text);
    char       *end;

    if(relative) *relative = *p == '+' || *p == '-';

    *value = strtol(p, &end, 10);

    if(end == p) return false;

    *text = skip_blanks(end);
    return true;
}

static bool colors_at(const char **text, shell_colors *colors)
{
    size_t used;

    if(!shell_parse_colors(*text, colors, &used)) return false;

    *text += used;
    return true;
}

static int usage(const char *usage_text)
{
    err_print("Usage: %s\n", usage_text);
    return 1;
}

/** A row or a column: 999 centres @p size cells, +n and -n count from @p cursor. False when off the screen. */
static bool place(long value, bool relative, unsigned cursor, unsigned size, unsigned limit, int *out)
{
    long at = value == 999 && !relative ? ((long)limit - (long)size) / 2 : relative ? (long)cursor + value : value;

    if(at < 0 || at >= (long)limit) return false;

    *out = (int)at;
    return true;
}

// ----- DRAWBOX

static const unsigned char styles[5][6] = {
    // Top left, top right, bottom left, bottom right, horizontal, vertical.
    { ' ',  ' ',  ' ',  ' ',  ' ',  ' '},
    {0xDA, 0xBF, 0xC0, 0xD9, 0xC4, 0xB3},
    {0xC9, 0xBB, 0xC8, 0xBC, 0xCD, 0xBA},
    {0xD6, 0xB7, 0xD3, 0xBD, 0xC4, 0xBA},
    {0xD5, 0xB8, 0xD4, 0xBE, 0xCD, 0xB3},
};

static void box(int top, int left, int bottom, int right, int style, unsigned char attribute, int fill)
{
    const unsigned char *s = styles[style];

    for(int r = top; r <= bottom; r++)
        for(int c = left; c <= right; c++)
        {
            bool edge_row = r == top || r == bottom, edge_column = c == left || c == right;

            if(edge_row && edge_column)
                put_box(r, c, s[r == top ? (c == left ? 0 : 1) : (c == left ? 2 : 3)], attribute);
            else if(edge_row)
                put_box(r, c, s[4], attribute);
            else if(edge_column)
                put_box(r, c, s[5], attribute);
            else if(fill >= 0)
                put_cell(r, c, ' ', (unsigned char)((fill << 4) | (attribute & 0x0F)));
        }
}

static int cmd_drawbox(const char *arguments)
{
    const char       *p = arguments;
    long              values[5];
    shell_colors      colors;
    int               fill = -1;
    bool              zoom = false, shadow = false;
    static const char usage_text[] =
        "DRAWBOX ulrow ulcol lrrow lrcol style [BRIght] [BLInk] fg ON [BRIght] bg [FILl bg] [ZOOm] [SHAdow]";

    screen_size(&columns, &rows);

    for(int i = 0; i < 5; i++)
        if(!number(&p, &values[i], NULL)) return usage(usage_text);

    if(values[4] < 0 || values[4] > 4 || !colors_at(&p, &colors)) return usage(usage_text);

    while(*(p = skip_blanks(p)))
    {
        size_t n = strcspn(p, " \t");

        if(n >= 3 && !strncasecmp(p, "FILL", n < 4 ? n : 4))
        {
            int color;

            p += n;

            if(!shell_parse_color(p, &color, &n)) return usage(usage_text);

            fill = color & 0x0F;
            p += n;
        }
        else if(n >= 3 && !strncasecmp(p, "ZOOM", n < 4 ? n : 4))
        {
            zoom = true;
            p += n;
        }
        else if(n >= 3 && !strncasecmp(p, "SHADOW", n < 6 ? n : 6))
        {
            shadow = true;
            p += n;
        }
        else
            return usage(usage_text);
    }

    // 999 centres: the corner after it is then the height or the width.
    long top = values[0], left = values[1], bottom = values[2], right = values[3];

    if(top == 999)
    {
        top    = ((long)rows - bottom) / 2;
        bottom = top + values[2] - 1;
    }

    if(left == 999)
    {
        left  = ((long)columns - right) / 2;
        right = left + values[3] - 1;
    }

    if(top < 0 || left < 0 || bottom < top || right < left || bottom >= (long)rows || right >= (long)columns)
        return usage(usage_text);

    // ZOOM grows the box from its centre, putting back what was under each step before the next.
    if(zoom)
    {
        int       width = (int)(right - left + 1), height = (int)(bottom - top + 1);
        uint16_t *saved = malloc(sizeof(uint16_t) * (size_t)width * (size_t)height);

        for(int r = 0; saved && r < height; r++)
            dos64_video_read_cells((unsigned)(top + r), (unsigned)left, saved + (size_t)r * (size_t)width,
                                   (size_t)width);

        for(int i = 1; saved && i < 4; i++)
        {
            long step_height = (bottom - top) * i / 4, step_width = (right - left) * i / 4;
            long middle_row = (top + bottom) / 2, middle_column = (left + right) / 2;

            box((int)(middle_row - step_height / 2), (int)(middle_column - step_width / 2),
                (int)(middle_row + step_height / 2), (int)(middle_column + step_width / 2), (int)values[4],
                colors.attribute, fill);
            dos64_sleep(20);

            for(int r = 0; r < height; r++)
                dos64_video_write_cells((unsigned)(top + r), (unsigned)left, saved + (size_t)r * (size_t)width,
                                        (size_t)width);
        }

        free(saved);
    }

    box((int)top, (int)left, (int)bottom, (int)right, (int)values[4], colors.attribute, fill);

    // SHADOW: the row below and the two columns to the right in normal text on black.
    if(shadow)
    {
        for(long c = left + 2; c <= right + 2; c++)
        {
            uint16_t cell = cell_at((int)bottom + 1, (int)c);

            put_cell((int)bottom + 1, (int)c, (unsigned char)(cell & 0xFF), 0x07 & (unsigned char)(cell >> 8));
        }

        for(long r = top + 1; r <= bottom; r++)
            for(long c = right + 1; c <= right + 2; c++)
            {
                uint16_t cell = cell_at((int)r, (int)c);

                put_cell((int)r, (int)c, (unsigned char)(cell & 0xFF), 0x07 & (unsigned char)(cell >> 8));
            }
    }

    return 0;
}

// ----- DRAWHLINE and DRAWVLINE

static unsigned char arm(int row, int column, char side)
{
    shell_arms arms;

    if(!shell_box_arms(box_at(row, column), &arms)) return 0;

    switch(side)
    {
        case 'u':
            return arms.up;
        case 'd':
            return arms.down;
        case 'l':
            return arms.left;
        default:
            return arms.right;
    }
}

static int draw_line(const char *arguments, bool vertical)
{
    const char       *p = arguments;
    long              row, column, length, style;
    shell_colors      colors;
    static const char usage_h[]  = "DRAWHLINE row column len style [BRIght] [BLInk] fg ON [BRIght] bg";
    static const char usage_v[]  = "DRAWVLINE row column len style [BRIght] [BLInk] fg ON [BRIght] bg";
    const char       *usage_text = vertical ? usage_v : usage_h;

    screen_size(&columns, &rows);

    if(!number(&p, &row, NULL) || !number(&p, &column, NULL) || !number(&p, &length, NULL) ||
       !number(&p, &style, NULL) || style < 1 || style > 2 || length < 1 || !colors_at(&p, &colors) || *skip_blanks(p))
        return usage(usage_text);

    if(row == 999) row = vertical ? ((long)rows - length) / 2 : (long)rows / 2;
    if(column == 999) column = vertical ? (long)columns / 2 : ((long)columns - length) / 2;

    if(row < 0 || column < 0 || row >= (long)rows || column >= (long)columns) return usage(usage_text);

    unsigned char weight = (unsigned char)style;

    for(long i = 0; i < length; i++)
    {
        int        r = (int)(vertical ? row + i : row), c = (int)(vertical ? column : column + i);
        shell_arms wanted;

        // Along the line both ways, but at its ends only where something meets it; across it where lines touch it.
        if(vertical)
            wanted =
                (shell_arms){i > 0 || arm(r - 1, c, 'd') ? weight : 0,
                             i + 1 < length || arm(r + 1, c, 'u') ? weight : 0, arm(r, c - 1, 'r'), arm(r, c + 1, 'l')};
        else
            wanted = (shell_arms){arm(r - 1, c, 'd'), arm(r + 1, c, 'u'), i > 0 || arm(r, c - 1, 'r') ? weight : 0,
                                  i + 1 < length || arm(r, c + 1, 'l') ? weight : 0};

        // A lone end still shows the line.
        if(vertical && !wanted.up && !wanted.down) wanted.up = wanted.down = weight;
        if(!vertical && !wanted.left && !wanted.right) wanted.left = wanted.right = weight;

        put_box(r, c, shell_box_join(box_at(r, c), wanted), colors.attribute);
    }

    return 0;
}

static int cmd_drawhline(const char *arguments) { return draw_line(arguments, false); }

static int cmd_drawvline(const char *arguments) { return draw_line(arguments, true); }

// ----- SCREEN, SCRPUT and VSCRPUT

/** Reads row and column, placing text of @p length (across, or down with @p down). */
static bool position(const char **p, size_t length, bool down, int *row, int *column)
{
    long     r, c;
    bool     relative_row, relative_column;
    unsigned cursor_row = 0, cursor_column = 0, shape;

    dos64_video_get_cursor(0, &cursor_row, &cursor_column, &shape);

    if(!number(p, &r, &relative_row) || !number(p, &c, &relative_column)) return false;

    return place(r, relative_row, cursor_row, down ? (unsigned)length : 1, rows, row) &&
           place(c, relative_column, cursor_column, down ? 1 : (unsigned)length, columns, column);
}

static int cmd_screen(const char *arguments)
{
    const char *p = arguments, *text;
    int         row, column;
    long        dummy;

    screen_size(&columns, &rows);

    // The text is what follows the two numbers.
    text = arguments;
    number(&text, &dummy, NULL);
    number(&text, &dummy, NULL);

    if(!position(&p, strlen(text), false, &row, &column)) return usage("SCREEN row column [text]");

    dos64_video_set_cursor((unsigned)row, (unsigned)column, 0);

    if(*p) out_print("%s", p);

    return 0;
}

static int put_text(const char *arguments, bool down)
{
    const char  *p = arguments, *text = arguments;
    int          row, column;
    long         dummy;
    shell_colors colors;

    screen_size(&columns, &rows);

    // Where the text is: after the numbers and the colours.
    number(&text, &dummy, NULL);
    number(&text, &dummy, NULL);

    if(!colors_at(&text, &colors) || !position(&p, strlen(text), down, &row, &column))
        return usage(down ? "VSCRPUT row col [BRIght] [BLInk] fg ON [BRIght] bg text"
                          : "SCRPUT row col [BRIght] [BLInk] fg ON [BRIght] bg text");

    for(size_t i = 0; text[i]; i++)
        put_cell(down ? row + (int)i : row, down ? column : column + (int)i, (unsigned char)text[i], colors.attribute);

    return 0;
}

static int cmd_scrput(const char *arguments) { return put_text(arguments, false); }

static int cmd_vscrput(const char *arguments) { return put_text(arguments, true); }

const builtin draw_builtins[] = {
    {  "DRAWBOX",   cmd_drawbox},
    {"DRAWHLINE", cmd_drawhline},
    {"DRAWVLINE", cmd_drawvline},
    {   "SCREEN",    cmd_screen},
    {   "SCRPUT",    cmd_scrput},
    {  "VSCRPUT",   cmd_vscrput},
    {       NULL,          NULL},
};