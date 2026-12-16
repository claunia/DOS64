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
 * @file lineinput.c
 * @brief COMMAND.COM's command line input: 4DOS's editing keys and history, drawn on the screen.
 *
 * Keys are read raw, one at a time, and lib/shell's editor does what each does; the line is drawn again from where
 * the prompt left the cursor, allowing for lines that wrap and screens that scroll. When the input is not the
 * keyboard, the console's own line input reads it.
 */

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <dos64/dos64.h>
#include <shell/edit.h>

#include "command.h"

#define HISTORY_LINES 256

static shell_history history;
static shell_editor  editor;
static bool          started;

typedef struct
{
    unsigned row, column;  ///< Where the line starts.
    unsigned columns, rows;
    size_t   drawn;  ///< How many characters the screen shows.
} screen_line;

static void place(const screen_line *s, size_t index)
{
    size_t at = s->column + index;

    dos64_video_set_cursor(s->row + (unsigned)(at / s->columns), (unsigned)(at % s->columns), 0);
}

/** Draws the line again, wiping what is left of a longer one, and puts the cursor where it is. */
static void draw(screen_line *s)
{
    size_t length = editor.length;
    size_t wipe   = s->drawn > length ? s->drawn - length : 0;
    char   blanks[64];

    place(s, 0);
    dos64_console_write(editor.text, length);
    memset(blanks, ' ', sizeof(blanks));

    for(size_t left = wipe; left;)
    {
        size_t n = left < sizeof(blanks) ? left : sizeof(blanks);

        dos64_console_write(blanks, n);
        left -= n;
    }

    // Writing past the bottom of the screen scrolled it: the line now starts higher.
    unsigned row, column, shape;
    size_t   end      = s->column + length + wipe;
    unsigned expected = s->row + (unsigned)(end / s->columns);

    if(dos64_video_get_cursor(0, &row, &column, &shape) >= 0 && row < expected) s->row -= expected - row;

    s->drawn = length;
    place(s, editor.cursor);
}

static void cursor_shape(void)
{
    // A block in overstrike, a line in insert.
    if(editor.overstrike)
        dos64_video_cursor_shape(0, 15, 0);
    else
        dos64_video_cursor_shape(13, 14, 0);
}

/** The action of a key: a character, or 0 and a scan code. False for keys without one. */
static bool action_of(int c, int scan, shell_edit_action *action)
{
    if(c) switch(c)
        {
            case 8:
                *action = SHELL_EDIT_BACKSPACE;
                return true;
            case 0x7F:
                *action = SHELL_EDIT_DELETE_WORD_RIGHT;
                return true;
            case 27:
                *action = SHELL_EDIT_CLEAR;
                return true;
            case 'L' - 64:
                *action = SHELL_EDIT_DELETE_WORD_LEFT;
                return true;
            case 'R' - 64:
                *action = SHELL_EDIT_DELETE_WORD_RIGHT;
                return true;
            case 'D' - 64:
                *action = SHELL_EDIT_FORGET;
                return true;
            case 'E' - 64:
                *action = SHELL_EDIT_LAST;
                return true;
            case 'K' - 64:
                *action = SHELL_EDIT_KEEP;
                return true;
            default:
                *action = SHELL_EDIT_CHAR;
                return c >= 32 || c == shell.syntax.escape;
        }

    switch(scan)
    {
        case 0x4B:
            *action = SHELL_EDIT_LEFT;
            return true;
        case 0x4D:
            *action = SHELL_EDIT_RIGHT;
            return true;
        case 0x73:
            *action = SHELL_EDIT_WORD_LEFT;
            return true;
        case 0x74:
            *action = SHELL_EDIT_WORD_RIGHT;
            return true;
        case 0x47:
            *action = SHELL_EDIT_HOME;
            return true;
        case 0x4F:
            *action = SHELL_EDIT_END;
            return true;
        case 0x52:
            *action = SHELL_EDIT_INSERT;
            return true;
        case 0x53:
            *action = SHELL_EDIT_DELETE;
            return true;
        case 0x77:
            *action = SHELL_EDIT_DELETE_TO_START;
            return true;
        case 0x75:
            *action = SHELL_EDIT_DELETE_TO_END;
            return true;
        case 0x48:
            *action = SHELL_EDIT_PREVIOUS;
            return true;
        case 0x50:
            *action = SHELL_EDIT_NEXT;
            return true;
        case 0x3D:
            *action = SHELL_EDIT_FILL;
            return true;
        default:
            return false;
    }
}

bool read_command_line(char *out, size_t size)
{
    if(!isatty(0))
    {
        long long length = dos64_console_line(out, size);

        if(length < 0) return false;

        out[length] = '\0';
        return true;
    }

    if(!started)
    {
        shell_history_init(&history, HISTORY_LINES);
        started = true;
    }

    screen_line      s = {0};
    dos64_video_mode mode;
    unsigned         shape;

    s.columns = 80;
    s.rows    = 25;

    if(dos64_video_get_mode(&mode) >= 0 && mode.columns && mode.rows)
    {
        s.columns = mode.columns;
        s.rows    = mode.rows;
    }

    dos64_video_get_cursor(0, &s.row, &s.column, &shape);
    shell_editor_start(&editor, &history);
    cursor_shape();

    int64_t old_mode = dos64_console_mode(DOS64_CONSOLE_RAW);
    bool    done = false, cancelled = false, keep = false;

    while(!done)
    {
        int c = (int)(dos64_console_read(0) & 0xFF), scan = 0;

        if(!c) scan = (int)(dos64_console_read(0) & 0xFF);

        shell_edit_action action;

        if(c == '\r' || c == '\n')
        {
            // Ctrl-Enter keeps the line in the history even when it was recalled unchanged.
            keep = c == '\n';
            done = true;
        }
        else if(c == 3)
            done = cancelled = true;
        else if(action_of(c, scan, &action))
        {
            shell_editor_do(&editor, action, (char)c);

            if(action == SHELL_EDIT_INSERT) cursor_shape();

            draw(&s);
        }
    }

    dos64_console_mode(old_mode > 0 ? DOS64_CONSOLE_RAW : 0);
    dos64_video_cursor_shape(13, 14, 0);

    // The line ends below the text, wherever the cursor was in it.
    place(&s, editor.length);
    out_print("%s\n", cancelled ? "^C" : "");

    if(cancelled)
    {
        out[0] = '\0';
        return true;
    }

    snprintf(out, size, "%s", editor.text);

    if(keep && history.count && !strcmp(history.lines[history.count - 1], out))
        shell_history_remove(&history, history.count - 1);

    shell_history_add(&history, out);

    return true;
}