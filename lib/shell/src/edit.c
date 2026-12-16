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
 * @file edit.c
 * @brief 4DOS command line editing and history, without the screen.
 */

#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <shell/edit.h>

// ----- History

void shell_history_init(shell_history *history, size_t capacity)
{ *history = (shell_history){NULL, 0, capacity, 0, true}; }

void shell_history_free(shell_history *history)
{
    for(size_t i = 0; i < history->count; i++) free(history->lines[i]);

    free(history->lines);
    history->lines = NULL;
    history->count = 0;
}

void shell_history_remove(shell_history *history, size_t index)
{
    if(index >= history->count) return;

    free(history->lines[index]);
    memmove(&history->lines[index], &history->lines[index + 1], sizeof(char *) * (history->count - index - 1));
    history->count--;
}

void shell_history_add(shell_history *history, const char *line)
{
    size_t length = strlen(line);

    if(!history->capacity || !length || line[0] == '@' || length < history->min_length) return;

    if(history->count && !strcmp(history->lines[history->count - 1], line)) return;

    if(history->count == history->capacity) shell_history_remove(history, 0);

    if(!history->lines)
    {
        history->lines = malloc(sizeof(char *) * history->capacity);

        if(!history->lines) return;
    }

    char *copy = malloc(length + 1);

    if(!copy) return;

    memcpy(copy, line, length + 1);
    history->lines[history->count++] = copy;
}

// ----- UTF-8

static bool continuation(char c) { return ((unsigned char)c & 0xC0) == 0x80; }

static bool wide_cells;  ///< Wide characters take two cells: the console shows a double-byte code page.

void shell_text_set_wide(bool wide) { wide_cells = wide; }

/** Whether a character is wide in East Asian text: CJK ideographs, kana, Hangul and full-width forms. */
static bool wide_character(uint32_t c)
{
    return (c >= 0x1100 && c <= 0x115F) || (c >= 0x2E80 && c <= 0x303E) || (c >= 0x3041 && c <= 0x33FF) ||
           (c >= 0x3400 && c <= 0x4DBF) || (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0xA000 && c <= 0xA4CF) ||
           (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFE30 && c <= 0xFE4F) ||
           (c >= 0xFF00 && c <= 0xFF60) || (c >= 0xFFE0 && c <= 0xFFE6);
}

/** The cells of the character that starts at @p at, of @p size bytes. */
static size_t character_cells(const char *text, size_t at, size_t size)
{
    const unsigned char *s = (const unsigned char *)text + at;

    if(!wide_cells || size < 3) return 1;

    uint32_t c = size == 3 ? (uint32_t)(s[0] & 0x0F) << 12 | (uint32_t)(s[1] & 0x3F) << 6 | (s[2] & 0x3F) : 0;

    return wide_character(c) ? 2 : 1;
}

size_t shell_text_cells(const char *text, size_t length)
{
    size_t cells = 0;

    for(size_t at = 0; at < length;)
    {
        size_t next = shell_text_next(text, length, at);

        cells += character_cells(text, at, next - at);
        at = next;
    }

    return cells;
}

size_t shell_text_next(const char *text, size_t length, size_t at)
{
    if(at >= length) return length;

    at++;

    // At most three continuation bytes go with a character.
    for(int i = 0; i < 3 && at < length && continuation(text[at]); i++) at++;

    return at;
}

size_t shell_text_previous(const char *text, size_t at)
{
    if(!at) return 0;

    at--;

    for(int i = 0; i < 3 && at && continuation(text[at]); i++) at--;

    return at;
}

/** The byte where the character at cell @p index starts. */
static size_t byte_of_cell(const char *text, size_t length, size_t index)
{
    size_t at = 0, cells = 0;

    while(cells < index && at < length)
    {
        size_t next = shell_text_next(text, length, at);

        cells += character_cells(text, at, next - at);
        at = next;
    }

    return at;
}

// ----- The line

void shell_editor_set(shell_editor *editor, const char *text)
{
    size_t length = strlen(text);

    // Cut at the start of a character.
    if(length >= SHELL_EDIT_MAX)
    {
        length = SHELL_EDIT_MAX - 1;

        while(length && continuation(text[length])) length--;
    }

    memcpy(editor->text, text, length);
    editor->text[length] = '\0';
    editor->length       = length;
    editor->cursor       = length;
}

bool shell_editor_replace(shell_editor *editor, size_t from, size_t to, const char *text)
{
    size_t length = strlen(text);

    if(to > editor->length) to = editor->length;
    if(from > to) return false;
    if(editor->length - (to - from) + length >= SHELL_EDIT_MAX) return false;

    memmove(editor->text + from + length, editor->text + to, editor->length - to + 1);
    memcpy(editor->text + from, text, length);
    editor->length = editor->length - (to - from) + length;
    editor->cursor = from + length;

    return true;
}

void shell_editor_start(shell_editor *editor, shell_history *history)
{
    bool overstrike = editor->overstrike;

    memset(editor, 0, sizeof(*editor));
    editor->overstrike = overstrike;
    editor->history    = history;
    editor->recall     = -1;
}

static bool blank(char c) { return c == ' ' || c == '\t'; }

static size_t word_left(const shell_editor *editor)
{
    size_t at = editor->cursor;

    while(at && blank(editor->text[at - 1])) at--;
    while(at && !blank(editor->text[at - 1])) at--;

    return at;
}

static size_t word_right(const shell_editor *editor)
{
    size_t at = editor->cursor;

    while(at < editor->length && !blank(editor->text[at])) at++;
    while(at < editor->length && blank(editor->text[at])) at++;

    return at;
}

/** Removes the characters from @p from to @p to, leaving the cursor at @p from. */
static bool cut(shell_editor *editor, size_t from, size_t to)
{
    if(from >= to) return false;

    memmove(editor->text + from, editor->text + to, editor->length - to + 1);
    editor->length -= to - from;
    editor->cursor = from;

    return true;
}

static bool starts_with(const char *line, const char *prefix)
{
    for(; *prefix; prefix++, line++)
        if(toupper((unsigned char)*line) != toupper((unsigned char)*prefix)) return false;

    return true;
}

/** Recalls the next line that matches, going back (@p step -1) or forward (+1). */
static bool recall(shell_editor *editor, int step)
{
    shell_history *history = editor->history;

    if(!history || !history->count) return false;

    if(!editor->searching)
    {
        memcpy(editor->match, editor->text, editor->length + 1);
        editor->searching = true;
    }

    long count = (long)history->count, at = editor->recall;

    for(long tried = 0; tried < count; tried++)
    {
        if(at < 0)
            at = step < 0 ? count - 1 : 0;
        else
        {
            at += step;

            if(at < 0 || at >= count)
            {
                if(!history->wrap) return false;

                at = at < 0 ? count - 1 : 0;
            }
        }

        if(starts_with(history->lines[at], editor->match))
        {
            editor->recall = at;
            shell_editor_set(editor, history->lines[at]);
            return true;
        }
    }

    return false;
}

bool shell_editor_insert(shell_editor *editor, const char *character, size_t length)
{
    size_t replaced = 0;

    editor->searching = false;

    if(editor->overstrike && editor->cursor < editor->length)
        replaced = shell_text_next(editor->text, editor->length, editor->cursor) - editor->cursor;

    if(editor->length - replaced + length >= SHELL_EDIT_MAX) return false;

    memmove(editor->text + editor->cursor + length, editor->text + editor->cursor + replaced,
            editor->length - editor->cursor - replaced + 1);
    memcpy(editor->text + editor->cursor, character, length);
    editor->length = editor->length - replaced + length;
    editor->cursor += length;

    return true;
}

bool shell_editor_do(shell_editor *editor, shell_edit_action action, char c)
{
    shell_history *history = editor->history;

    // Any key but Up and Down ends a search through the history.
    if(action != SHELL_EDIT_PREVIOUS && action != SHELL_EDIT_NEXT) editor->searching = false;

    switch(action)
    {
        case SHELL_EDIT_CHAR:
            return shell_editor_insert(editor, &c, 1);
        case SHELL_EDIT_LEFT:
            if(!editor->cursor) return false;

            editor->cursor = shell_text_previous(editor->text, editor->cursor);
            return true;
        case SHELL_EDIT_RIGHT:
            if(editor->cursor == editor->length) return false;

            editor->cursor = shell_text_next(editor->text, editor->length, editor->cursor);
            return true;
        case SHELL_EDIT_WORD_LEFT:
            editor->cursor = word_left(editor);
            return true;
        case SHELL_EDIT_WORD_RIGHT:
            editor->cursor = word_right(editor);
            return true;
        case SHELL_EDIT_HOME:
            editor->cursor = 0;
            return true;
        case SHELL_EDIT_END:
            editor->cursor = editor->length;
            return true;
        case SHELL_EDIT_INSERT:
            editor->overstrike = !editor->overstrike;
            return true;
        case SHELL_EDIT_DELETE:
            return cut(editor, editor->cursor, shell_text_next(editor->text, editor->length, editor->cursor));
        case SHELL_EDIT_BACKSPACE:
            return editor->cursor && cut(editor, shell_text_previous(editor->text, editor->cursor), editor->cursor);
        case SHELL_EDIT_DELETE_WORD_LEFT:
            return cut(editor, word_left(editor), editor->cursor);
        case SHELL_EDIT_DELETE_WORD_RIGHT:
            return cut(editor, editor->cursor, word_right(editor));
        case SHELL_EDIT_DELETE_TO_START:
            return cut(editor, 0, editor->cursor);
        case SHELL_EDIT_DELETE_TO_END:
            return cut(editor, editor->cursor, editor->length);
        case SHELL_EDIT_CLEAR:
            shell_editor_set(editor, "");
            editor->recall = -1;
            return true;
        case SHELL_EDIT_PREVIOUS:
            return recall(editor, -1);
        case SHELL_EDIT_NEXT:
            return recall(editor, 1);
        case SHELL_EDIT_FILL:
        {
            if(!history || !history->count) return false;

            // The last line from the character under the cursor on, counting characters rather than bytes.
            const char *last   = history->lines[history->count - 1];
            size_t      length = strlen(last);
            size_t      cursor = editor->cursor;
            size_t      from   = byte_of_cell(last, length, shell_text_cells(editor->text, cursor));
            size_t      rest   = length - from;

            if(from >= length) return false;

            if(cursor + rest >= SHELL_EDIT_MAX)
            {
                rest = SHELL_EDIT_MAX - 1 - cursor;

                while(rest && continuation(last[from + rest])) rest--;
            }

            memcpy(editor->text + cursor, last + from, rest);
            editor->text[cursor + rest] = '\0';
            editor->length              = cursor + rest;
            editor->cursor              = editor->length;
            return true;
        }
        case SHELL_EDIT_FORGET:
        {
            if(!history || editor->recall < 0 || (size_t)editor->recall >= history->count) return false;

            long removed = editor->recall;

            shell_history_remove(history, (size_t)removed);
            shell_editor_set(editor, "");

            // The line before it, when there is one.
            if(removed > 0)
            {
                editor->recall = removed - 1;
                shell_editor_set(editor, history->lines[editor->recall]);
            }
            else
                editor->recall = -1;

            return true;
        }
        case SHELL_EDIT_LAST:
            if(!history || !history->count) return false;

            editor->recall = (long)history->count - 1;
            shell_editor_set(editor, history->lines[editor->recall]);
            return true;
        case SHELL_EDIT_KEEP:
            if(history) shell_history_add(history, editor->text);

            shell_editor_set(editor, "");
            editor->recall = -1;
            return true;
    }

    return false;
}