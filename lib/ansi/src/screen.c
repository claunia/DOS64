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
 * @brief The screens of LOCK and LOGIN: text with ANSI's colours and cursor movements, and a field for a password.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ansi/parser.h>
#include <ansi/screen.h>
#include <dos64/dos64.h>

#define FILE_BYTES (64 * 1024)  ///< Of a screen's text, at most.
#define PATH_BYTES 1024
#define PLAIN      0x07

static char *read_file(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");

    if(!file) return NULL;

    char *data = malloc(FILE_BYTES);

    *length = data ? fread(data, 1, FILE_BYTES, file) : 0;
    fclose(file);
    return data;
}

static void put(ansi_screen *s, uint8_t character)
{
    if(s->column >= s->columns)
    {
        if(!s->wrap) return;

        s->column = 0;
        s->row++;
    }

    if(s->row >= s->rows) return;

    s->cells[s->row * s->columns + s->column] = (uint16_t)(character | s->attribute << 8);

    // ANSI_SCREEN_MARK, written anywhere, is where the password goes.
    size_t keep = sizeof(s->recent) - 1;

    memmove(s->recent, s->recent + 1, keep);
    memmove(s->recent_row, s->recent_row + 1, keep * sizeof(*s->recent_row));
    memmove(s->recent_column, s->recent_column + 1, keep * sizeof(*s->recent_column));
    memmove(s->recent_attribute, s->recent_attribute + 1, keep);
    s->recent[keep]           = (char)character;
    s->recent_row[keep]       = s->row;
    s->recent_column[keep]    = s->column;
    s->recent_attribute[keep] = s->attribute;
    s->column++;

    if(!memcmp(s->recent, ANSI_SCREEN_MARK, sizeof(s->recent)))
    {
        s->has_field       = true;
        s->field_row       = s->recent_row[0];
        s->field_column    = s->recent_column[0];
        s->field_attribute = s->recent_attribute[0];
    }
}

static void erase(ansi_screen *s, unsigned from, unsigned to)
{
    for(unsigned i = from; i < to && i < s->columns * s->rows; i++) s->cells[i] = (uint16_t)(' ' | s->attribute << 8);
}

static void act(ansi_screen *s, const ansi_action *a)
{
    unsigned at = s->row * s->columns + s->column;

    switch(a->kind)
    {
        case ANSI_SHOW:
            if(a->a == '\r')
                s->column = 0;
            else if(a->a == '\n')
                s->row++;
            else if(a->a == '\b')
                s->column = s->column ? s->column - 1 : 0;
            else if(a->a == '\t')
                s->column = (s->column / 8 + 1) * 8;
            else if(a->a != 7 && a->a != 0x1A)
                put(s, (uint8_t)a->a);
            break;
        case ANSI_ATTRIBUTE:
            s->attribute = (uint8_t)a->a;
            break;
        case ANSI_CURSOR_TO:
            s->column = a->a < 0 ? 0 : (unsigned)a->a < s->columns ? (unsigned)a->a : s->columns - 1;
            s->row    = a->b < 0 ? 0 : (unsigned)a->b < s->rows ? (unsigned)a->b : s->rows - 1;
            break;
        case ANSI_CURSOR_BY:
        {
            int column = (int)s->column + a->a, row = (int)s->row + a->b;

            s->column = column < 0 ? 0 : (unsigned)column < s->columns ? (unsigned)column : s->columns - 1;
            s->row    = row < 0 ? 0 : (unsigned)row < s->rows ? (unsigned)row : s->rows - 1;
            break;
        }
        case ANSI_SAVE_CURSOR:
            s->saved_row    = s->row;
            s->saved_column = s->column;
            break;
        case ANSI_RESTORE_CURSOR:
            s->row    = s->saved_row;
            s->column = s->saved_column;
            break;
        case ANSI_ERASE_DISPLAY:
            if(a->a == 0) erase(s, at, s->columns * s->rows);
            if(a->a == 1) erase(s, 0, at + 1);

            if(a->a == 2)
            {
                erase(s, 0, s->columns * s->rows);
                s->row = s->column = 0;
            }

            break;
        case ANSI_ERASE_LINE:
        {
            unsigned start = s->row * s->columns;

            if(a->a == 0) erase(s, at, start + s->columns);
            if(a->a == 1) erase(s, start, at + 1);
            if(a->a == 2) erase(s, start, start + s->columns);
            break;
        }
        case ANSI_SET_MODE:
        case ANSI_RESET_MODE:
            if(a->a == 7) s->wrap = a->kind == ANSI_SET_MODE;
            break;
        default:
            break;
    }
}

void ansi_screen_draw(ansi_screen *s, const char *text, size_t length)
{
    ansi_parser parser;
    ansi_action action;

    ansi_init(&parser);
    dos64_video_read_cells(0, 0, s->cells, s->columns * s->rows);
    s->row = s->column = 0;
    s->attribute       = PLAIN;
    s->wrap            = true;
    s->has_field       = false;
    memset(s->recent, 0, sizeof(s->recent));

    for(size_t i = 0; i < length; i++)
    {
        bool pending = ansi_feed(&parser, (uint8_t)text[i], s->attribute, &action);

        act(s, &action);

        if(pending)
        {
            ansi_pending(&parser, &action);
            act(s, &action);
        }
    }

    // Without the mark, the field goes where the text ended.
    if(!s->has_field)
    {
        s->field_row       = s->row < s->rows ? s->row : s->rows - 1;
        s->field_column    = s->column + ANSI_SCREEN_FIELD <= s->columns ? s->column : s->columns - ANSI_SCREEN_FIELD;
        s->field_attribute = 0x70;
    }

    dos64_video_write_cells(0, 0, s->cells, s->columns * s->rows);
}

/** Shows the field with a star for each character typed, the cursor after them. */
static void show_field(const ansi_screen *s, size_t typed)
{
    uint16_t cells[ANSI_SCREEN_FIELD];

    // The field has the colours the mark was written in, reverse ones in DR-DOS's screens.
    uint8_t attribute = s->field_attribute;

    for(size_t i = 0; i < ANSI_SCREEN_FIELD; i++) cells[i] = (uint16_t)((i < typed ? '*' : ' ') | attribute << 8);

    dos64_video_write_cells(s->field_row, s->field_column, cells, ANSI_SCREEN_FIELD);
    dos64_video_set_cursor(s->field_row, s->field_column + (unsigned)(typed < ANSI_SCREEN_FIELD ? typed : typed - 1),
                           0);
}

void ansi_screen_read(const ansi_screen *s, char out[ANSI_SCREEN_FIELD + 1])
{
    size_t length = 0;

    show_field(s, 0);

    for(;;)
    {
        int key = (int)(dos64_console_read(0) & 0xFF);

        if(key == 0)
        {
            dos64_console_read(0);
            continue;
        }

        if(key == '\r') break;

        if(key == 8 && length)
            length--;
        else if(key == 27)
            length = 0;
        else if(key >= ' ' && length < ANSI_SCREEN_FIELD)
            out[length++] = (char)key;

        show_field(s, length);
    }

    out[length] = '\0';
}

void ansi_screen_wait_enter(const ansi_screen *s)
{
    dos64_video_set_cursor(s->rows - 1, 0, 0);

    for(;;)
    {
        int key = (int)(dos64_console_read(0) & 0xFF);

        if(key == '\r') return;
        if(key == 0) dos64_console_read(0);
    }
}

char *ansi_screen_load(const char *directory, const char *name, const char *fallback, size_t *length)
{
    char path[PATH_BYTES];

    snprintf(path, sizeof(path), "%s%s", directory, name);

    char *text = read_file(path, length);

    if(text) return text;

    *length = strlen(fallback);
    return strdup(fallback);
}

bool ansi_screen_open(ansi_screen *s)
{
    dos64_video_mode mode;

    memset(s, 0, sizeof(*s));

    if(dos64_video_get_mode(&mode) < 0 || mode.graphics)
    {
        dos64_video_set_mode(3, 0);
        dos64_video_get_mode(&mode);
    }

    s->columns = mode.columns ? mode.columns : 80;
    s->rows    = mode.rows ? mode.rows : 25;
    s->cells   = calloc((size_t)s->columns * s->rows, sizeof(*s->cells));
    return s->cells != NULL;
}

void ansi_screen_close(ansi_screen *s)
{
    for(size_t i = 0; s->cells && i < (size_t)s->columns * s->rows; i++) s->cells[i] = ' ' | PLAIN << 8;

    if(s->cells) dos64_video_write_cells(0, 0, s->cells, s->columns * s->rows);

    dos64_video_set_cursor(0, 0, 0);
    free(s->cells);
    s->cells = NULL;
}