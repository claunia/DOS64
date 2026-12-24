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
 * @file viewlay.c
 * @brief The full-screen view's layout, the kinds of its command lines, its command line's editing and its panes'
 * lines, apart from the screen so that the host's tests run them.
 *
 * On 80 x 25 the panes take rows 1 to 22, under the title bar, above DEBUG's command line and the keys: the code
 * (8 rows with its title), the call stack beside the locals (4), memory (3) and the output (7) on the left, the
 * registers (20) and the watched expressions (2) in a column of 23 on the right. A taller screen gives the code half
 * of its extra rows, the stack and the locals a quarter, memory an eighth and the output the rest; on the right, the
 * watches take them all. A wider one widens the left panes.
 */

#include <ctype.h>
#include <string.h>

#include <tui/tui.h>

#include "viewlay.h"

// ----- The layout

// The left panes' rows, with their titles, on a screen of 25 rows.
#define CODE_ROWS      8
#define BAND_ROWS      4
#define MEMORY_ROWS    3
#define OUTPUT_ROWS    7
#define REGISTERS_ROWS 20  ///< The title, 16 general registers, RIP, RFLAGS and the flags.

static view_box box(int row, int column, int rows, int columns)
{ return (view_box){.shown = true, .row = row, .column = column, .rows = rows, .columns = columns}; }

bool view_layout_make(unsigned columns, unsigned rows, view_pane zoomed, view_layout *out)
{
    memset(out, 0, sizeof(*out));

    if(columns < VIEW_MIN_COLUMNS || rows < VIEW_MIN_ROWS) return false;

    out->area_top     = 1;
    out->area_bottom  = (int)rows - 3;
    out->command_row  = (int)rows - 2;
    out->status_row   = (int)rows - 1;
    out->divider      = -1;
    out->band_divider = -1;

    int height = out->area_bottom - out->area_top + 1;

    if(zoomed < VIEW_PANES)
    {
        out->panes[zoomed] = box(out->area_top, 0, height, (int)columns);
        return true;
    }

    int left  = (int)columns - VIEW_RIGHT_WIDTH - 1;
    int extra = height - (CODE_ROWS + BAND_ROWS + MEMORY_ROWS + OUTPUT_ROWS);
    int code = CODE_ROWS + extra / 2, band = BAND_ROWS + extra / 4, memory = MEMORY_ROWS + extra / 8;
    int output = height - code - band - memory;
    int row    = out->area_top;
    int stack  = left / 2;

    out->divider               = left;
    out->panes[VIEW_PANE_CODE] = box(row, 0, code, left);
    row += code;
    out->panes[VIEW_PANE_STACK]  = box(row, 0, band, stack);
    out->panes[VIEW_PANE_LOCALS] = box(row, stack + 1, band, left - stack - 1);
    out->band_divider            = stack;
    out->band_row                = row;
    out->band_rows               = band;
    row += band;
    out->panes[VIEW_PANE_MEMORY] = box(row, 0, memory, left);
    row += memory;
    out->panes[VIEW_PANE_OUTPUT]    = box(row, 0, output, left);
    out->panes[VIEW_PANE_REGISTERS] = box(out->area_top, left + 1, REGISTERS_ROWS, VIEW_RIGHT_WIDTH);
    out->panes[VIEW_PANE_WATCHES] =
        box(out->area_top + REGISTERS_ROWS, left + 1, height - REGISTERS_ROWS, VIEW_RIGHT_WIDTH);
    return true;
}

// ----- Command lines

static const char *skip_blanks(const char *p)
{
    while(*p == ' ' || *p == '\t') p++;

    return p;
}

/** Whether @p p starts with @p word, in any case. */
static bool same_word(const char *p, const char *word)
{
    for(; *word; p++, word++)
        if(toupper((unsigned char)*p) != *word) return false;

    return true;
}

view_line_kind view_line_classify(const char *line)
{
    const char *p = skip_blanks(line);

    if(!*p) return VIEW_LINE_EMPTY;

    if(*p == '.')
    {
        size_t length = 0;

        p++;

        while(isalpha((unsigned char)p[length])) length++;

        if(length == 1 && strchr("SNO", toupper((unsigned char)*p))) return VIEW_LINE_RUNS;
        if(length == 4 && same_word(p, "VIEW")) return VIEW_LINE_VIEW;

        return VIEW_LINE_PLAIN;
    }

    char        letter = (char)toupper((unsigned char)*p);
    const char *rest   = skip_blanks(p + 1);

    switch(letter)
    {
        case 'G':
        case 'P':
        case 'T':
            return VIEW_LINE_RUNS;
        case 'A':
            return VIEW_LINE_ASKS;
        case 'E':
            // E address alone asks for each byte; with a list it writes it at once.
            while(*rest && *rest != ' ' && *rest != '\t' && *rest != ',') rest++;

            return *skip_blanks(rest) ? VIEW_LINE_PLAIN : VIEW_LINE_ASKS;
        case 'R':
            // R alone shows the registers; R with a register's name asks for its value.
            return *rest ? VIEW_LINE_ASKS : VIEW_LINE_PLAIN;
        case 'Q':
            return *rest ? VIEW_LINE_PLAIN : VIEW_LINE_QUIT;
        default:
            return VIEW_LINE_PLAIN;
    }
}

// ----- The command line

view_edit_result view_edit_key(view_edit *edit, uint16_t key)
{
    switch(key)
    {
        case 8:
            if(!edit->cursor) return VIEW_EDIT_CHANGED;

            memmove(edit->text + edit->cursor - 1, edit->text + edit->cursor, edit->length - edit->cursor + 1);
            edit->cursor--;
            edit->length--;
            return VIEW_EDIT_CHANGED;
        case TUI_KEY_DELETE:
            if(edit->cursor < edit->length)
            {
                memmove(edit->text + edit->cursor, edit->text + edit->cursor + 1, edit->length - edit->cursor);
                edit->length--;
            }

            return VIEW_EDIT_CHANGED;
        case TUI_KEY_LEFT:
            if(edit->cursor) edit->cursor--;

            return VIEW_EDIT_CHANGED;
        case TUI_KEY_RIGHT:
            if(edit->cursor < edit->length) edit->cursor++;

            return VIEW_EDIT_CHANGED;
        case TUI_KEY_HOME:
            edit->cursor = 0;
            return VIEW_EDIT_CHANGED;
        case TUI_KEY_END:
            edit->cursor = edit->length;
            return VIEW_EDIT_CHANGED;
        case 27:
            view_edit_clear(edit);
            return VIEW_EDIT_CHANGED;
        case '\r':
            return VIEW_EDIT_ENTER;
        default:
            break;
    }

    if(key < ' ' || key > 0xFF || key == 0x7F) return VIEW_EDIT_NOT_MINE;
    if(edit->length + 1 >= sizeof(edit->text)) return VIEW_EDIT_CHANGED;

    memmove(edit->text + edit->cursor + 1, edit->text + edit->cursor, edit->length - edit->cursor + 1);
    edit->text[edit->cursor++] = (char)key;
    edit->length++;
    return VIEW_EDIT_CHANGED;
}

void view_edit_clear(view_edit *edit)
{
    edit->text[0] = '\0';
    edit->length  = 0;
    edit->cursor  = 0;
}

// ----- Lines of text

void view_log_clear(view_log *log)
{
    log->first = 0;
    log->count = 0;
    log->open  = false;
}

/** The last line, a new one when the last has ended. */
static char *open_line(view_log *log)
{
    if(log->open && log->count) return log->lines[(log->first + log->count - 1) % VIEW_LOG_LINES];

    if(log->count == VIEW_LOG_LINES)
        log->first = (log->first + 1) % VIEW_LOG_LINES;
    else
        log->count++;

    char *line = log->lines[(log->first + log->count - 1) % VIEW_LOG_LINES];

    line[0]   = '\0';
    log->open = true;
    return line;
}

void view_log_add(view_log *log, const char *text, size_t length)
{
    for(size_t i = 0; i < length; i++)
    {
        char c = text[i];

        if(c == '\r') continue;

        if(c == '\n')
        {
            open_line(log);
            log->open = false;
            continue;
        }

        char  *line = open_line(log);
        size_t used = strlen(line);

        // A line too long for an entry goes on in the next.
        if(used + 1 >= VIEW_LOG_WIDTH)
        {
            log->open = false;
            line      = open_line(log);
            used      = 0;
        }

        if(c == '\t')
        {
            do line[used++] = ' ';
            while(used % 8 && used + 1 < VIEW_LOG_WIDTH);
        }
        else
            line[used++] = c;

        line[used] = '\0';
    }
}

static const char *log_line(const view_log *log, size_t index)
{ return log->lines[(log->first + index) % VIEW_LOG_LINES]; }

/** The rows a line takes, wrapped to @p width. */
static size_t line_rows(const char *line, int width)
{
    size_t length = strlen(line);

    if(width <= 0 || length <= (size_t)width) return 1;

    return (length + (size_t)width - 1) / (size_t)width;
}

size_t view_log_rows(const view_log *log, int width)
{
    size_t rows = 0;

    for(size_t i = 0; i < log->count; i++) rows += line_rows(log_line(log, i), width);

    return rows;
}

bool view_log_row(const view_log *log, int width, size_t index, char *out, size_t size)
{
    for(size_t i = 0; i < log->count; i++)
    {
        const char *line  = log_line(log, i);
        size_t      rows  = line_rows(line, width);
        size_t      piece = width > 0 ? (size_t)width : strlen(line);

        if(index >= rows)
        {
            index -= rows;
            continue;
        }

        const char *from = line + index * piece;
        size_t      n    = strlen(from);

        if(n > piece) n = piece;
        if(n >= size) n = size ? size - 1 : 0;

        if(size)
        {
            memcpy(out, from, n);
            out[n] = '\0';
        }

        return true;
    }

    return false;
}

void view_frame_brief(char *line)
{
    // "%c%-2u %016llX  ": the mark, the number, a blank, 16 digits and two blanks.
    if(strlen(line) < 22 || (line[0] != ' ' && line[0] != '>') || line[3] != ' ' || line[20] != ' ' || line[21] != ' ')
        return;

    for(int i = 4; i < 20; i++)
        if(!isxdigit((unsigned char)line[i])) return;

    memmove(line + 4, line + 22, strlen(line + 22) + 1);
}

void view_flags_text(uint64_t flags, char *out, size_t size)
{
    static const struct
    {
        uint64_t    bit;
        const char *set, *clear;
    } names[] = {
        {0x800, "OV", "NV"},
        {0x400, "DN", "UP"},
        {0x200, "EI", "DI"},
        {0x080, "NG", "PL"},
        {0x040, "ZR", "NZ"},
        {0x010, "AC", "NA"},
        {0x004, "PE", "PO"},
        {0x001, "CY", "NC"},
    };

    size_t used = 0;

    if(!size) return;

    out[0] = '\0';

    for(unsigned i = 0; i < sizeof(names) / sizeof(names[0]) && used + 3 < size; i++)
    {
        const char *name = flags & names[i].bit ? names[i].set : names[i].clear;

        if(i) out[used++] = ' ';

        out[used++] = name[0];
        out[used++] = name[1];
        out[used]   = '\0';
    }
}

size_t view_scroll(size_t top, size_t row, size_t visible)
{
    if(!visible) return row;
    if(row < top) return row;
    if(row >= top + visible) return row - visible + 1;

    return top;
}