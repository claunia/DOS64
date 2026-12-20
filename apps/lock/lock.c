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
 * @file lock.c
 * @brief LOCK: locks the computer until its password is typed, as DR-DOS 6's did (D240).
 *
 * LOCK password shows LOCK.TXT, beside LOCK.EXE, with the password's field where it says <PASSWORD>, and keeps the
 * keyboard to itself with the keyboard's secure mode until the password, up to 12 characters in either case, is
 * typed; after a wrong one it shows LOCK.ERR until Enter. Both are text with ANSI's colours and cursor movements, which
 * lib/ansi's parser reads into the screen's cells, with or without ANSI.SYS. Until LOGIN gives the system a key, the
 * password is LOCK's argument.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ansi/parser.h>
#include <dos64/dos64.h>

#define PATH_BYTES     1024
#define PASSWORD_CHARS 12           ///< Characters of LOCK's password, at most.
#define FILE_BYTES     (64 * 1024)  ///< Of LOCK.TXT and LOCK.ERR, at most.
#define FIELD_MARK     "<PASSWORD>"
#define PLAIN          0x07

/** The screen LOCK draws on: its cells, the cursor, and where the password's field is. */
typedef struct
{
    uint16_t *cells;
    unsigned  columns, rows;
    unsigned  row, column;
    uint8_t   attribute;
    bool      wrap;
    unsigned  saved_row, saved_column;
    bool      has_field;
    unsigned  field_row, field_column;
    uint8_t   field_attribute;

    // The last characters shown, to find FIELD_MARK.
    char     recent[sizeof(FIELD_MARK) - 1];
    unsigned recent_row[sizeof(FIELD_MARK) - 1], recent_column[sizeof(FIELD_MARK) - 1];
    uint8_t  recent_attribute[sizeof(FIELD_MARK) - 1];
} screen;

static void usage(void)
{
    printf("Locks the computer until its password is typed.\n\n"
           "LOCK password\n\n"
           "  password  What unlocks it: up to 12 letters, digits or signs, in\n"
           "            either case.\n\n"
           "While it is locked, LOCK shows LOCK.TXT, kept beside LOCK.EXE, and keeps\n"
           "every key, Ctrl+Alt+Del too, until the password is typed and Enter\n"
           "pressed; a wrong one shows LOCK.ERR.\n");
}

/** Reads a whole screen file, or NULL. */
static char *read_file(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");

    if(!file) return NULL;

    char *data = malloc(FILE_BYTES);

    *length = data ? fread(data, 1, FILE_BYTES, file) : 0;
    fclose(file);
    return data;
}

static void put(screen *s, uint8_t character)
{
    if(s->column >= s->columns)
    {
        if(!s->wrap) return;

        s->column = 0;
        s->row++;
    }

    if(s->row >= s->rows) return;

    s->cells[s->row * s->columns + s->column] = (uint16_t)(character | s->attribute << 8);

    // FIELD_MARK, written anywhere, is where the password goes.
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

    if(!memcmp(s->recent, FIELD_MARK, sizeof(s->recent)))
    {
        s->has_field       = true;
        s->field_row       = s->recent_row[0];
        s->field_column    = s->recent_column[0];
        s->field_attribute = s->recent_attribute[0];
    }
}

static void erase(screen *s, unsigned from, unsigned to)
{
    for(unsigned i = from; i < to && i < s->columns * s->rows; i++) s->cells[i] = (uint16_t)(' ' | s->attribute << 8);
}

static void act(screen *s, const ansi_action *a)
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

/** Draws a screen file over what the screen shows, and shows it. */
static void draw(screen *s, const char *text, size_t length)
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
        s->field_column    = s->column + PASSWORD_CHARS <= s->columns ? s->column : s->columns - PASSWORD_CHARS;
        s->field_attribute = 0x70;
    }

    dos64_video_write_cells(0, 0, s->cells, s->columns * s->rows);
}

/** Shows the field with a star for each character typed, the cursor after them. */
static void show_field(const screen *s, size_t typed)
{
    uint16_t cells[PASSWORD_CHARS];

    // The field has the colours the mark was written in, reverse ones in LOCK.TXT, as DR-DOS's had.
    uint8_t attribute = s->field_attribute;

    for(size_t i = 0; i < PASSWORD_CHARS; i++) cells[i] = (uint16_t)((i < typed ? '*' : ' ') | attribute << 8);

    dos64_video_write_cells(s->field_row, s->field_column, cells, PASSWORD_CHARS);
    dos64_video_set_cursor(s->field_row, s->field_column + (unsigned)(typed < PASSWORD_CHARS ? typed : typed - 1), 0);
}

/** Reads a password into the field until Enter. */
static void read_password(const screen *s, char *out)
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
        else if(key >= ' ' && length < PASSWORD_CHARS)
            out[length++] = (char)key;

        show_field(s, length);
    }

    out[length] = '\0';
}

/** Waits for Enter, as LOCK.ERR asks. */
static void wait_enter(void)
{
    for(;;)
    {
        int key = (int)(dos64_console_read(0) & 0xFF);

        if(key == '\r') return;
        if(key == 0) dos64_console_read(0);
    }
}

static bool same_password(const char *a, const char *b)
{
    for(; *a && *b; a++, b++)
        if(toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;

    return !*a && !*b;
}

/** LOCK.TXT's or LOCK.ERR's text: the file beside LOCK.EXE, or a plain one when it is missing. */
static char *screen_file(const char *program, const char *name, const char *fallback, size_t *length)
{
    char        path[PATH_BYTES];
    const char *slash = strrchr(program, '\\');

    snprintf(path, sizeof(path), "%.*s%s", slash ? (int)(slash - program + 1) : 0, slash ? program : "", name);

    char *text = read_file(path, length);

    if(text) return text;

    *length = strlen(fallback);
    return strdup(fallback);
}

int main(int argc, char **argv)
{
    if(argc > 1 && (!strcmp(argv[1], "/?") || !dos64_stricmp(argv[1], "/H")))
    {
        usage();
        return 0;
    }

    if(argc < 2)
    {
        printf("A password must be given to lock the computer, as system security is not on.\n");
        return 1;
    }

    if(argc > 2 || strlen(argv[1]) > PASSWORD_CHARS)
    {
        printf("Invalid password: it is one word of 12 characters at most.\n");
        return 1;
    }

    const char *password = argv[1];
    size_t      locked_length, error_length;
    char       *locked = screen_file(
        argv[0], "LOCK.TXT",
        "\x1b[2J\x1b[10;30HThe computer is locked.\x1b[13;30HPassword: \x1b[7m" FIELD_MARK "\x1b[0m", &locked_length);
    char *wrong = screen_file(argv[0], "LOCK.ERR",
                              "\x1b[15;24H\x1b[7m Wrong password: press Enter to try again \x1b[0m", &error_length);

    // A text mode to draw on.
    dos64_video_mode mode;

    if(dos64_video_get_mode(&mode) < 0 || mode.graphics)
    {
        dos64_video_set_mode(3, 0);
        dos64_video_get_mode(&mode);
    }

    screen s = {.columns = mode.columns ? mode.columns : 80, .rows = mode.rows ? mode.rows : 25};

    s.cells = calloc((size_t)s.columns * s.rows, sizeof(*s.cells));

    if(!s.cells || !locked || !wrong)
    {
        printf("Not enough memory to lock the computer.\n");
        return 1;
    }

    // Only LOCK has the keyboard from now on, and Ctrl+C is a character like any other.
    dos64_keyboard_secure(1);

    int64_t console = dos64_console_mode(DOS64_CONSOLE_RAW);
    dos64_mouse_hide();

    char typed[PASSWORD_CHARS + 1];

    for(;;)
    {
        draw(&s, locked, locked_length);
        read_password(&s, typed);

        if(same_password(typed, password)) break;

        draw(&s, wrong, error_length);
        dos64_video_set_cursor(s.rows - 1, 0, 0);
        wait_enter();
    }

    // Unlocked: a clean screen, as DR-DOS left it.
    for(size_t i = 0; i < (size_t)s.columns * s.rows; i++) s.cells[i] = ' ' | PLAIN << 8;

    dos64_video_write_cells(0, 0, s.cells, s.columns * s.rows);
    dos64_video_set_cursor(0, 0, 0);
    dos64_console_mode(console >= 0 ? (unsigned)console : 0);
    dos64_keyboard_secure(0);
    dos64_mouse_show();

    free(s.cells);
    free(locked);
    free(wrong);
    return 0;
}