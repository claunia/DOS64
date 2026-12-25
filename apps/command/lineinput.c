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
 * the prompt left the cursor, allowing for lines that wrap and screens that scroll. Tab completes file names, and
 * variable names after a %; at the start of a line, only programs and directories. When the input is not the
 * keyboard, the console's own line input reads it. The line is UTF-8, as the console gives typed characters, and each
 * character takes a cell.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <nls/codepage.h>
#include <shell/edit.h>
#include <shell/keys.h>
#include <shell/select.h>

#include "command.h"

static shell_editor editor;

typedef struct
{
    unsigned row, column;  ///< Where the line starts.
    unsigned columns, rows;
    size_t   drawn;  ///< How many characters the screen shows.
} screen_line;

/** Puts the cursor on the character that starts at byte @p index of the line. */
static void place(const screen_line *s, size_t index)
{
    size_t at = s->column + shell_text_cells(editor.text, index);

    dos64_video_set_cursor(s->row + (unsigned)(at / s->columns), (unsigned)(at % s->columns), 0);
}

/** Draws the line again, wiping what is left of a longer one, and puts the cursor where it is. */
static void draw(screen_line *s)
{
    size_t length = shell_text_cells(editor.text, editor.length);
    size_t wipe   = s->drawn > length ? s->drawn - length : 0;
    char   blanks[64];

    place(s, 0);
    dos64_console_write(editor.text, editor.length);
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
    // CursorOver and CursorIns: the share of the cell, from its bottom, that the cursor fills.
    unsigned percent = editor.overstrike ? shell.cursor_overstrike : shell.cursor_insert;
    unsigned lines   = percent * 16 / 100;

    if(!lines)
        dos64_video_cursor_shape(0, 0, 1);
    else
        dos64_video_cursor_shape(16 - lines, 15, 0);
}

// ----- Filename completion

typedef struct
{
    bool   active;
    size_t start, end;  ///< The span of the line the matches go in.
    char   directory[PATH_BYTES];
    char **names;
    size_t count, capacity;
    long   index;
} completion;

static completion matches;

static void completion_end(void)
{
    for(size_t i = 0; i < matches.count; i++) free(matches.names[i]);

    free(matches.names);
    matches = (completion){0};
}

static bool add_match(const char *name)
{
    if(matches.count == matches.capacity)
    {
        size_t capacity = matches.capacity ? matches.capacity * 2 : 64;
        char **grown    = realloc(matches.names, capacity * sizeof(*grown));

        if(!grown) return false;

        matches.names    = grown;
        matches.capacity = capacity;
    }

    if(!(matches.names[matches.count] = strdup(name))) return false;

    matches.count++;
    return true;
}

static int by_name(const void *a, const void *b) { return dos64_stricmp(*(char *const *)a, *(char *const *)b); }

static bool is_program(const char *name)
{
    const char *dot = strrchr(name, '.');

    return dot && (!dos64_stricmp(dot, ".COM") || !dos64_stricmp(dot, ".EXE") || !dos64_stricmp(dot, ".BTM") ||
                   !dos64_stricmp(dot, ".BAT"));
}

/** Gathers what the word before the cursor completes to: file names, or variable names after a %. */
static bool completion_start(void)
{
    size_t start  = editor.cursor;
    bool   quoted = false;

    // The word: back to a blank outside quotes, or to a ; in an include list.
    for(size_t i = 0; i < editor.cursor; i++)
        if(editor.text[i] == '"') quoted = !quoted;

    while(start && (quoted || (editor.text[start - 1] != ' ' && editor.text[start - 1] != '\t')) &&
          editor.text[start - 1] != ';')
    {
        if(editor.text[start - 1] == '"')
        {
            if(quoted) break;

            quoted = true;
        }

        start--;
    }

    char word[PATH_BYTES];
    bool first = true;

    snprintf(word, sizeof(word), "%.*s", (int)(editor.cursor - start), editor.text + start);

    for(size_t i = 0; i < start; i++)
        if(editor.text[i] != ' ' && editor.text[i] != '\t' && editor.text[i] != '@') first = false;

    // Quotes around the word are not part of what it matches.
    char   unquoted[PATH_BYTES];
    size_t n = 0;

    for(const char *p = word; *p && n + 1 < sizeof(unquoted); p++)
        if(*p != '"') unquoted[n++] = *p;

    unquoted[n] = '\0';
    matches     = (completion){.active = true, .start = start, .end = editor.cursor, .index = -1};

    if(unquoted[0] == '%')
    {
        // Variable names.
        for(int i = 0; i < env_count(); i++)
        {
            const char *entry  = env_entry(i);
            size_t      length = strcspn(entry, "=");
            char        name[PATH_BYTES];

            snprintf(name, sizeof(name), "%%%.*s", (int)length, entry);

            if(!dos64_strnicmp(name, unquoted, strlen(unquoted))) add_match(name);
        }
    }
    else
    {
        const char *slash = strrchr(unquoted, '\\');
        const char *name  = slash ? slash + 1 : (unquoted[0] && unquoted[1] == ':' ? unquoted + 2 : unquoted);
        char        pattern[PATH_BYTES], search[PATH_BYTES + 2];

        snprintf(matches.directory, sizeof(matches.directory), "%.*s", (int)(name - unquoted), unquoted);
        snprintf(pattern, sizeof(pattern), "%s%s", name, shell_has_wildcards(name) ? "" : "*");
        snprintf(search, sizeof(search), "%s*", matches.directory);

        // CompleteHidden: hidden and system files too.
        unsigned attributes = DOS64_ATTR_DIRECTORY | DOS64_ATTR_READ_ONLY;

        if(shell.complete_hidden) attributes |= DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM;

        dos64_find_data data;
        int64_t         handle = dos64_find_first(search, attributes, &data);

        if(handle >= 0)
        {
            do
            {
                bool        directory = data.info.attributes & DOS64_ATTR_DIRECTORY;
                const char *listed    = listed_name(&data);

                if(!strcmp(data.name, ".") || !strcmp(data.name, "..")) continue;
                if(!shell_wildcard(pattern, listed)) continue;

                // At the start of a line, only what can be run, and directories to change to.
                if(first && !directory && !is_program(listed)) continue;

                char shown[PATH_BYTES];

                // A directory ends with \ at the start of a line, and everywhere with AppendToDir. A name the code page
                // cannot spell is completed by its alias, which can be typed.
                snprintf(shown, sizeof(shown), "%s%s", listed,
                         directory && (first || shell.append_to_directories) ? "\\" : "");
                add_match(shown);
            } while(dos64_find_next(handle, &data) >= 0);

            dos64_find_close(handle);
        }
    }

    if(!matches.count)
    {
        completion_end();
        return false;
    }

    qsort(matches.names, matches.count, sizeof(char *), by_name);

    return true;
}

/** Shows the match @p step on from the one shown; false at either end. */
static bool completion_step(int step)
{
    if(!matches.active && !completion_start()) return false;

    long next = matches.index + step;

    if(next < 0 || next >= (long)matches.count) return false;

    char text[PATH_BYTES * 2];
    bool blank = strpbrk(matches.directory, " &^|<>") || strpbrk(matches.names[next], " &^|<>");

    snprintf(text, sizeof(text), "%s%s%s%s", blank ? "\"" : "", matches.directory, matches.names[next],
             blank ? "\"" : "");

    if(!shell_editor_replace(&editor, matches.start, matches.end, text)) return false;

    matches.end   = editor.cursor;
    matches.index = next;

    return true;
}

/** F10: keeps the name shown and puts the next one after it. */
static bool completion_keep(void)
{
    if(!matches.active || matches.index < 0) return completion_step(1);

    if(!shell_editor_replace(&editor, matches.end, matches.end, " ")) return false;

    matches.start = matches.end = editor.cursor;

    return completion_step(1);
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

/** Whether the command line has a use of its own for a key, which keystroke aliases then cannot take. */
static bool editing_key(int c, int scan)
{
    shell_edit_action action;

    if(c == '\t' || c == '\r' || c == '\n' || c == 3) return true;

    switch(scan)
    {
        case 0x0F:
        case 0x42:
        case 0x43:
        case 0x44:
        case 0x49:
        case 0x51:
        case 0x84:
        case 0x76:
            return true;
        default:
            return action_of(c, scan, &action);
    }
}

/** Reads a line starting with @p initial; with @p command, with the history, completion and windows of the prompt. */
static bool edit_line(const char *initial, bool command, char *out, size_t size)
{
    // SETDOS /L1 reads lines whole, as COMMAND.COM did.
    if(!dos64_is_console(0) || (command && shell.line_input))
    {
        long long length = dos64_console_line(out, size);

        if(length < 0) return false;

        out[length] = '\0';
        line_to_utf8(out, size);
        return true;
    }

    shell_history *history = command ? command_history() : NULL;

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
    follow_console_cells();
    shell_editor_start(&editor, history);
    shell_editor_set(&editor, initial ? initial : "");

    // Each line starts in the mode EditMode says, unless an Init mode keeps the last line's.
    if(shell.edit_mode == EDIT_OVERSTRIKE) editor.overstrike = true;
    if(shell.edit_mode == EDIT_INSERT) editor.overstrike = false;

    if(history)
    {
        history->min_length = shell.history_min;
        history->wrap       = shell.history_wrap;
    }

    cursor_shape();

    if(editor.length) draw(&s);

    int64_t     old_mode = dos64_console_mode(DOS64_CONSOLE_RAW);
    bool        done = false, cancelled = false, keep = false, quiet = false, run_now = false;
    const char *alias;
    char        picked[SHELL_EDIT_MAX];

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
        else if(command && !editing_key(c, scan) &&
                (alias = alias_for_key(shell_key_typed((unsigned)c, (unsigned)scan).code, &run_now)))
        {
            // A keystroke alias: on the line to finish, or run without being shown.
            completion_end();

            if(run_now)
            {
                snprintf(picked, sizeof(picked), "%s", alias);
                shell_editor_set(&editor, "");
                done = quiet = true;
            }
            else
                shell_editor_set(&editor, alias);

            draw(&s);
        }
        else if(command && (scan == 0x49 || scan == 0x51 || scan == 0x84 || scan == 0x76))
        {
            // PgUp or PgDn: the history window, of the lines starting with what was typed; with Ctrl, directories.
            bool edit = false, chosen;

            completion_end();

            if(scan == 0x49 || scan == 0x51)
                chosen = history_window(editor.text, picked, sizeof(picked), &edit);
            else
                chosen = directory_window(picked, sizeof(picked), &edit);

            if(chosen && (edit || scan == 0x49 || scan == 0x51))
            {
                shell_editor_set(&editor, picked);
                done = !edit;

                // A line picked from the history is a recalled one.
                for(size_t i = history->count; scan != 0x84 && scan != 0x76 && i-- > 0;)
                    if(!strcmp(history->lines[i], picked))
                    {
                        editor.recall = (long)i;
                        break;
                    }
            }
            else if(chosen)
            {
                // A directory picked is changed to without its command being shown.
                shell_editor_set(&editor, "");
                done = quiet = true;
            }

            draw(&s);
        }
        else if(command && (c == '\t' || scan == 0x0F || scan == 0x42 || scan == 0x43 || scan == 0x44))
        {
            // Tab or F9 the next name, Shift-Tab or F8 the one before, F10 keeps one and goes on.
            if(scan == 0x44)
                completion_keep();
            else
                completion_step(scan == 0x0F || scan == 0x42 ? -1 : 1);

            draw(&s);
            continue;
        }
        else if(c >= 0xC2 && c <= 0xF4)
        {
            // A character beyond ASCII: the rest of its UTF-8 follows.
            char   character[4] = {(char)c};
            size_t length       = c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;

            for(size_t i = 1; i < length; i++) character[i] = (char)(dos64_console_read(0) & 0xFF);

            completion_end();
            shell_editor_insert(&editor, character, length);
            draw(&s);
        }
        else if(action_of(c, scan, &action))
        {
            completion_end();
            shell_editor_do(&editor, action, (char)c);

            if(action == SHELL_EDIT_INSERT) cursor_shape();

            draw(&s);
        }
    }

    completion_end();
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

    snprintf(out, size, "%s", quiet ? picked : editor.text);

    if(quiet || !history) return true;

    // A recalled line run unchanged stays where it is in the history, unless Ctrl-Enter, HistCopy or HistMove put it
    // at the end.
    bool recalled =
        editor.recall >= 0 && (size_t)editor.recall < history->count && !strcmp(history->lines[editor.recall], out);

    if(recalled && !keep && !shell.history_copy && !shell.history_move) return true;

    if(recalled && (keep || shell.history_move)) shell_history_remove(history, (size_t)editor.recall);

    // HistDups: First keeps the older line and drops the new one, Last drops the older one.
    for(size_t i = 0; shell.history_duplicates != 'O' && i < history->count; i++)
        if(!strcmp(history->lines[i], out))
        {
            if(shell.history_duplicates == 'F') return true;

            shell_history_remove(history, i--);
        }

    shell_history_add(history, out);

    return true;
}

void follow_console_cells(void)
{
    int64_t             active   = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);
    const nls_codepage *codepage = active > 0 ? nls_codepage_find((uint16_t)active) : NULL;

    shell_text_set_wide(codepage && codepage->lead_bytes);
}

bool read_command_line(char *out, size_t size) { return edit_line(NULL, true, out, size); }

bool read_input_line(const char *initial, char *out, size_t size) { return edit_line(initial, false, out, size); }