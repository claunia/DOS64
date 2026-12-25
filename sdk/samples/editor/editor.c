// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file editor.c
 * @brief A small full-screen text editor of one file, with the keys and the mouse: the text screen written cell by
 * cell, the keys read as key words, and the mouse's clicks and wheel.
 *
 * EDITOR file edits a text file, or a new one. The arrows, Home, End, PgUp, PgDn, Ctrl+Home, Ctrl+End, Ctrl+Left and
 * Ctrl+Right move; Ins switches between inserting and overwriting; Enter, Backspace and Del split and join lines; F2
 * saves; Esc ends, asking first when the text changed. The mouse's left button puts the cursor where it is pressed, and
 * its wheel scrolls. Tabs are made spaces as the file is read, and lines end with a carriage return and a line feed as
 * it is saved.
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

/// Key words' scan codes, the high byte, for the keys without a character.
#define KEY_F2         0x3C
#define KEY_HOME       0x47
#define KEY_UP         0x48
#define KEY_PAGE_UP    0x49
#define KEY_LEFT       0x4B
#define KEY_RIGHT      0x4D
#define KEY_END        0x4F
#define KEY_DOWN       0x50
#define KEY_PAGE_DOWN  0x51
#define KEY_INSERT     0x52
#define KEY_DELETE     0x53
#define KEY_CTRL_LEFT  0x73
#define KEY_CTRL_RIGHT 0x74
#define KEY_CTRL_END   0x75
#define KEY_CTRL_HOME  0x77

#define TEXT  0x17  ///< The text's colours: light grey on blue.
#define BAR   0x70  ///< The title and keys rows'.
#define WIDTH 80
#define TAB   8
#define WHEEL 3  ///< Lines a wheel step scrolls.

/** A line of the text, without its end. */
typedef struct
{
    char  *text;
    size_t length, size;
} line;

static line       *lines;
static size_t      count, capacity;    ///< Lines in use, and room for.
static size_t      top, left;          ///< The first line and column shown.
static size_t      y, x;               ///< The cursor, in the text.
static unsigned    rows = 25, height;  ///< The screen's rows, and the text's.
static bool        overwrite, modified;
static const char *file_name;
static char        message[81];

static void *grow(void *memory, size_t size)
{
    void *bigger = realloc(memory, size);

    if(!bigger)
    {
        printf("Out of memory.\n");
        exit(1);
    }

    return bigger;
}

/** Makes room in @p l for @p length characters. */
static void reserve(line *l, size_t length)
{
    if(length < l->size) return;

    l->size = length + 32;
    l->text = grow(l->text, l->size);
}

/** Inserts an empty line before line @p at. */
static void insert_line(size_t at)
{
    if(count == capacity)
    {
        capacity = capacity ? capacity * 2 : 64;
        lines    = grow(lines, capacity * sizeof(line));
    }

    memmove(&lines[at + 1], &lines[at], (count - at) * sizeof(line));
    lines[at] = (line){NULL, 0, 0};
    count++;
}

static void delete_line(size_t at)
{
    free(lines[at].text);
    memmove(&lines[at], &lines[at + 1], (count - at - 1) * sizeof(line));
    count--;
}

/** Inserts @p c at column @p at of @p l, padding with blanks a line shorter than that. */
static void insert_char(line *l, size_t at, char c)
{
    reserve(l, (at > l->length ? at : l->length) + 1);

    while(l->length < at) l->text[l->length++] = ' ';

    memmove(l->text + at + 1, l->text + at, l->length - at);
    l->text[at] = c;
    l->length++;
}

/** Reads the file into the lines: one empty line for a file that is not there yet. */
static void load(void)
{
    FILE *file = fopen(file_name, "rb");

    insert_line(0);

    if(!file)
    {
        snprintf(message, sizeof(message), "A new file.");
        return;
    }

    int c;

    while((c = fgetc(file)) != EOF)
    {
        line *l = &lines[count - 1];

        if(c == '\n')
            insert_line(count);
        else if(c == '\t')
            do insert_char(l, l->length, ' ');
            while(l->length % TAB);
        else if(c != '\r' && c != 0x1A)
            insert_char(l, l->length, (char)c);
    }

    // The line after the last line end is only kept when it has something.
    if(count > 1 && lines[count - 1].length == 0) delete_line(count - 1);

    fclose(file);
}

static bool save(void)
{
    FILE *file = fopen(file_name, "wb");

    if(!file)
    {
        snprintf(message, sizeof(message), "%s cannot be written.", file_name);
        return false;
    }

    for(size_t i = 0; i < count; i++)
    {
        fwrite(lines[i].text ? lines[i].text : "", 1, lines[i].length, file);
        fputs("\r\n", file);
    }

    if(fclose(file) != 0)
    {
        snprintf(message, sizeof(message), "%s could not be saved.", file_name);
        return false;
    }

    snprintf(message, sizeof(message), "Saved %zu lines.", count);
    modified = false;
    return true;
}

/**
 * Writes @p text in a row of the screen, in @p attribute, padded to its width with blanks. The row is written as cells:
 * a string written as INT 10h AH=13h wrote it goes on as a teletype, and its last character on the last row would
 * scroll the screen up.
 */
static void bar(unsigned row, const char *text, unsigned attribute)
{
    uint16_t cells[WIDTH];
    size_t   length = strlen(text);

    for(size_t i = 0; i < WIDTH; i++) cells[i] = (uint16_t)(attribute << 8 | (uint8_t)(i < length ? text[i] : ' '));

    dos64_video_write_cells(row, 0, cells, WIDTH);
}

/** Draws the screen: the title row, the text window from row 1, and the keys row, then places the cursor. */
static void draw(void)
{
    // The window follows the cursor.
    if(y < top) top = y;

    if(y >= top + height) top = y - height + 1;

    if(x < left) left = x;

    if(x >= left + WIDTH) left = x - WIDTH + 1;

    char title[WIDTH + 1];

    snprintf(title, sizeof(title), " EDITOR  %-40.40s Line %-5zu Col %-4zu %s %s", file_name, y + 1, x + 1,
             overwrite ? "OVR" : "INS", modified ? "*" : " ");
    bar(0, title, BAR);

    // Each row is written at once, as 80 cells of a character and its colours.
    for(unsigned r = 0; r < height; r++)
    {
        uint16_t cells[WIDTH];
        size_t   at = top + r;

        for(unsigned c = 0; c < WIDTH; c++)
        {
            char ch = ' ';

            if(at < count && left + c < lines[at].length) ch = lines[at].text[left + c];

            cells[c] = (uint16_t)(TEXT << 8 | (uint8_t)ch);
        }

        dos64_video_write_cells(1 + r, 0, cells, WIDTH);
    }

    bar(rows - 1,
        message[0] ? message : " F2 Save  Esc Quit  Ins Insert/Overwrite  Mouse: click to move, wheel to scroll", BAR);
    message[0] = 0;
    dos64_video_set_cursor(1 + (unsigned)(y - top), (unsigned)(x - left), 0);
    dos64_video_cursor_shape(overwrite ? 0 : 13, 15, 0);
}

/** Waits for a key, following the mouse meanwhile; returns its key word. */
static unsigned wait_key(void)
{
    bool pressed = false;

    for(;;)
    {
        int64_t word = dos64_keyboard_read();

        if(word >= 0) return (unsigned)word;

        dos64_mouse_status mouse;

        if(dos64_mouse_get_status(&mouse) >= 0)
        {
            // The left button puts the cursor on the cell it is pressed on, 8 pixels across and down to a cell, in
            // the text, and keeps it there while it is held.
            if(mouse.buttons & DOS64_MOUSE_LEFT)
            {
                int row = mouse.y / 8 - 1, column = mouse.x / 8;

                if(row >= 0 && row < (int)height)
                {
                    size_t to = top + (size_t)row;

                    y = to < count ? to : count - 1;
                    x = left + (size_t)column;
                    draw();
                }

                pressed = true;
            }
            else
                pressed = false;

            // The wheel scrolls the text without moving the cursor more than it has to.
            if(mouse.wheel && !pressed)
            {
                long long scrolled = (long long)top + mouse.wheel * WHEEL;
                size_t    most     = count > height ? count - height : 0;

                top = scrolled < 0 ? 0 : (size_t)scrolled > most ? most : (size_t)scrolled;

                if(y < top) y = top;

                if(y >= top + height) y = top + height - 1;

                draw();
            }
        }

        dos64_video_wait_retrace();
    }
}

/** Asks @p question in the keys row; returns the character typed, upper-cased. */
static int ask(const char *question)
{
    bar(rows - 1, question, 0x4F);

    unsigned word = wait_key();
    int      c    = (int)(word & 0xFF);

    return c >= 'a' && c <= 'z' ? c - 32 : c;
}

/** Does what a key word asks; returns false when the editor is to end. */
static bool edit(unsigned word)
{
    unsigned char c    = (unsigned char)(word & 0xFF);
    unsigned      scan = word >> 8;
    line         *l    = &lines[y];

    // Keys without a character have 0, or E0h for the extended keyboard's own keys, in the low byte.
    if(c == 0 || c == 0xE0)
    {
        switch(scan)
        {
            case KEY_UP:
                if(y) y--;
                break;
            case KEY_DOWN:
                if(y + 1 < count) y++;
                break;
            case KEY_LEFT:
                if(x) x--;
                break;
            case KEY_RIGHT:
                x++;
                break;
            case KEY_HOME:
                x = 0;
                break;
            case KEY_END:
                x = l->length;
                break;
            case KEY_PAGE_UP:
                y = y > height ? y - height : 0;
                break;
            case KEY_PAGE_DOWN:
                y = y + height < count ? y + height : count - 1;
                break;
            case KEY_CTRL_HOME:
                y = x = 0;
                break;
            case KEY_CTRL_END:
                y = count - 1;
                x = lines[y].length;
                break;
            case KEY_CTRL_LEFT:
                // A word to the left: back over blanks, then over the word.
                if(x > l->length) x = l->length;

                while(x && l->text[x - 1] == ' ') x--;

                while(x && l->text[x - 1] != ' ') x--;
                break;
            case KEY_CTRL_RIGHT:
                while(x < l->length && l->text[x] != ' ') x++;

                while(x < l->length && l->text[x] == ' ') x++;
                break;
            case KEY_INSERT:
                overwrite = !overwrite;
                break;
            case KEY_DELETE:
                if(x < l->length)
                {
                    memmove(l->text + x, l->text + x + 1, l->length - x - 1);
                    l->length--;
                    modified = true;
                }
                else if(y + 1 < count)
                {
                    // At the end of a line, Del joins the next one to it.
                    line *next = &lines[y + 1];

                    reserve(l, x + next->length);

                    while(l->length < x) l->text[l->length++] = ' ';

                    if(next->length) memcpy(l->text + l->length, next->text, next->length);

                    l->length += next->length;
                    delete_line(y + 1);
                    modified = true;
                }
                break;
            case KEY_F2:
                save();
                break;
        }

        return true;
    }

    switch(c)
    {
        case 0x1B:
            if(!modified) return false;

            switch(ask(" The text changed. Save it? (Y/N, Esc goes back)"))
            {
                case 'Y':
                    return !save();
                case 'N':
                    return false;
                default:
                    return true;
            }
        case '\r':
        {
            // Enter splits the line at the cursor.
            size_t at = x < l->length ? x : l->length;

            insert_line(y + 1);
            l = &lines[y];

            line *next = &lines[y + 1];

            reserve(next, l->length - at);

            if(l->length > at) memcpy(next->text, l->text + at, l->length - at);

            next->length = l->length - at;
            l->length    = at;
            y++;
            x        = 0;
            modified = true;
            break;
        }
        case '\b':
            if(x > l->length)
                x--;
            else if(x)
            {
                memmove(l->text + x - 1, l->text + x, l->length - x);
                l->length--;
                x--;
                modified = true;
            }
            else if(y)
            {
                // At the start of a line, Backspace joins it to the one above.
                y--;
                x = lines[y].length;
                edit(KEY_DELETE << 8);
            }
            break;
        case '\t':
            do edit(' ');
            while(x % TAB);
            break;
        default:
            if(c < ' ') break;

            if(overwrite && x < l->length)
                l->text[x] = (char)c;
            else
                insert_char(l, x, (char)c);

            x++;
            modified = true;
    }

    return true;
}

int main(int argc, char **argv)
{
    if(argc != 2 || !strcmp(argv[1], "/?"))
    {
        printf("A small full-screen text editor.\n\nEDITOR file\n");
        return argc == 2 ? 0 : 1;
    }

    file_name = argv[1];
    load();

    // The screen and the cursor as they were, to be put back at the end.
    dos64_video_mode mode;
    unsigned         cursor_row, cursor_column, shape;

    dos64_video_get_mode(&mode);
    dos64_video_get_cursor(0, &cursor_row, &cursor_column, &shape);
    rows   = mode.rows;
    height = rows - 2;

    // The mouse, when there is one, goes over the text, but not over the title and keys rows.
    bool mouse = dos64_mouse_reset() > 0;

    if(mouse)
    {
        dos64_mouse_range_y(8, (int)height * 8);
        dos64_mouse_show();
    }

    draw();

    while(edit(wait_key())) draw();

    if(mouse) dos64_mouse_reset();

    dos64_rect all = {0, 0, (uint16_t)(rows - 1), WIDTH - 1};

    dos64_video_scroll(&all, 0, 0x07);
    dos64_video_set_cursor(0, 0, 0);
    dos64_video_cursor_shape(shape >> 8, shape & 0xFF, 0);

    return 0;
}