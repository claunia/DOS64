// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file tree.c
 * @brief A directory tree browsed with the arrow keys in a text window: each directory read with DOS64's find calls
 * when it is opened, the window drawn into the text screen's cells, and the screen put back as it was at the end.
 *
 * TREE.EXE [directory], typed with its extension as COMMAND.COM has a TREE command of its own, starts at the directory
 * given, or at the root of the current drive. Up and Down move, PgUp, PgDn, Home and End go further, Right opens a
 * directory and Left closes it or goes to its parent; Enter ends the program and writes the chosen directory's full
 * name, which Esc does not.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define COLUMNS 80
#define ROWS    25
#define TOP     1  ///< The window's frame, rows TOP to BOTTOM.
#define BOTTOM  (ROWS - 2)
#define LINES   (BOTTOM - TOP - 1)  ///< Rows inside the frame.

#define FRAME    0x1F  ///< White on blue.
#define TEXT     0x17  ///< Grey on blue.
#define SELECTED 0x70  ///< Black on grey.
#define STATUS   0x30  ///< Black on cyan.

#define ESC   0x1B
#define ENTER 0x0D

/** A directory of the tree. Its subdirectories are read the first time it is opened. */
typedef struct node
{
    char          name[DOS64_DIRECTORY_MAX];  ///< As shown: the long name, or the short one if the code page lacks it.
    char          path[DOS64_DIRECTORY_MAX];  ///< Its full name.
    struct node  *parent;
    struct node **children;
    size_t        count;
    int           read;  ///< Its subdirectories have been read.
    int           open;  ///< They are shown below it.
    int           last;  ///< It is the last of its parent's: its line is drawn with an end, not a branch.
    int           depth;
} node;

/** The lines the tree shows now, open directories with their subdirectories below them. */
static node **lines;
static size_t line_count, line_room;

static int by_name(const void *a, const void *b)
{ return dos64_stricmp((*(node *const *)a)->name, (*(node *const *)b)->name); }

/** True when @p name is all ASCII, which every code page shows as it is. */
static int is_ascii(const char *name)
{
    for(; *name; name++)
        if((unsigned char)*name >= 0x80) return 0;

    return 1;
}

/** Reads the subdirectories of @p n, sorted by name. */
static void read_children(node *n)
{
    char            pattern[DOS64_DIRECTORY_MAX + 4];
    dos64_find_data data;
    size_t          room   = 0;
    size_t          length = strlen(n->path);

    n->read = 1;
    snprintf(pattern, sizeof(pattern), "%s%s*.*", n->path, length && n->path[length - 1] == '\\' ? "" : "\\");

    // Asking for directories finds them with the files; the files are left out here.
    int64_t search = dos64_find_first(pattern, DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM, &data);

    for(int64_t found = search; found >= 0; found = dos64_find_next(search, &data))
    {
        if(!(data.info.attributes & DOS64_ATTR_DIRECTORY) || !strcmp(data.name, ".") || !strcmp(data.name, ".."))
            continue;

        if(n->count == room)
        {
            room        = room ? room * 2 : 16;
            n->children = realloc(n->children, room * sizeof(node *));
        }

        node *child = calloc(1, sizeof(node));

        snprintf(child->name, sizeof(child->name), "%s",
                 is_ascii(data.name) || !data.short_name[0] ? data.name : data.short_name);
        snprintf(child->path, sizeof(child->path), "%s%s%s", n->path, length && n->path[length - 1] == '\\' ? "" : "\\",
                 data.name);
        child->parent = n;
        child->depth  = n->depth + 1;

        n->children[n->count++] = child;
    }

    if(search >= 0) dos64_find_close(search);

    qsort(n->children, n->count, sizeof(node *), by_name);

    if(n->count) n->children[n->count - 1]->last = 1;
}

static void add_lines(node *n)
{
    if(line_count == line_room)
    {
        line_room = line_room ? line_room * 2 : 64;
        lines     = realloc(lines, line_room * sizeof(node *));
    }

    lines[line_count++] = n;

    if(n->open)
        for(size_t i = 0; i < n->count; i++) add_lines(n->children[i]);
}

/** Writes @p length bytes of @p text at a row and column, filling the rest up to @p width with spaces. */
static void put(unsigned row, unsigned column, const char *text, size_t width, unsigned attribute)
{
    uint16_t cells[COLUMNS];
    size_t   length = strlen(text);

    for(size_t i = 0; i < width; i++)
        cells[i] = (uint16_t)(attribute << 8 | (i < length ? (unsigned char)text[i] : ' '));

    dos64_video_write_cells(row, column, cells, width);
}

/** The frame, in code page 437's double lines, with a title in its top edge. */
static void draw_frame(const char *title)
{
    char edge[COLUMNS + 1];

    memset(edge, 0xCD, COLUMNS);
    edge[0]           = (char)0xC9;
    edge[COLUMNS - 1] = (char)0xBB;
    edge[COLUMNS]     = 0;
    put(TOP, 0, edge, COLUMNS, FRAME);
    edge[0]           = (char)0xC8;
    edge[COLUMNS - 1] = (char)0xBC;
    put(BOTTOM, 0, edge, COLUMNS, FRAME);

    for(unsigned row = TOP + 1; row < BOTTOM; row++)
    {
        put(row, 0, "\xBA", 1, FRAME);
        put(row, COLUMNS - 1, "\xBA", 1, FRAME);
    }

    char text[COLUMNS];

    snprintf(text, sizeof(text), " %s ", title);
    put(TOP, 2, text, strlen(text) < COLUMNS - 4 ? strlen(text) : COLUMNS - 4, FRAME);
    put(0, 0, " TREE: a directory tree, browsed", COLUMNS, STATUS);
    put(ROWS - 1, 0, " \x18\x19 PgUp PgDn Home End: move   \x1A: open   \x1B: close   Enter: choose   Esc: quit",
        COLUMNS, STATUS);
}

/**
 * The line of @p n: a branch for each directory above it that has more below, as TREE draws them, then its own,
 * a + for a directory not opened yet, and its name.
 */
static void format_line(const node *n, char *text, size_t size)
{
    char   prefix[DOS64_DIRECTORY_MAX];
    size_t at = 0;

    // The ancestors' columns, from the root's child down to the parent: a line where there are siblings below.
    for(int depth = n->depth - 1; depth >= 1; depth--)
    {
        const node *above = n;

        for(int up = n->depth; up > depth; up--) above = above->parent;

        if(at + 3 < sizeof(prefix))
        {
            memcpy(prefix + at, above->last ? "   " : "\xB3  ", 3);
            at += 3;
        }
    }

    // The root has no branch; the others a branch, or an end for the last one.
    if(n->depth > 0 && at + 3 < sizeof(prefix))
    {
        memcpy(prefix + at, n->last ? "\xC0\xC4\xC4" : "\xC3\xC4\xC4", 3);
        at += 3;
    }

    prefix[at] = 0;

    const char *mark = n->read && !n->count ? " " : n->open ? "-" : "+";

    snprintf(text, size, " %s%s%s", prefix, mark, n->name);
}

static void draw(size_t top, size_t selected)
{
    for(unsigned row = 0; row < LINES; row++)
    {
        char   text[COLUMNS * 2];
        size_t index = top + row;

        text[0] = 0;

        if(index < line_count) format_line(lines[index], text, sizeof(text));

        put(TOP + 1 + row, 1, text, COLUMNS - 2, index == selected ? SELECTED : TEXT);
    }
}

int main(int argc, char **argv)
{
    node root = {0};

    // The full name of where it starts, as TRUENAME gives it: the root of the current drive by default.
    if(dos64_truename(argc > 1 ? argv[1] : "\\", root.path, sizeof(root.path)) < 0)
    {
        printf("No such directory: %s\n", argc > 1 ? argv[1] : "\\");
        return 1;
    }

    snprintf(root.name, sizeof(root.name), "%s", root.path);
    root.last = 1;
    read_children(&root);
    root.open = 1;

    // The screen as it was, to put back at the end, and the cursor hidden.
    static uint16_t saved[ROWS][COLUMNS];
    unsigned        cursor_row, cursor_column, shape;

    for(unsigned row = 0; row < ROWS; row++) dos64_video_read_cells(row, 0, saved[row], COLUMNS);

    dos64_video_get_cursor(0, &cursor_row, &cursor_column, &shape);
    dos64_video_cursor_shape(0, 0, 1);
    draw_frame(root.path);

    size_t top = 0, selected = 0;
    node  *chosen = NULL;

    for(;;)
    {
        line_count = 0;
        add_lines(&root);

        if(selected >= line_count) selected = line_count - 1;

        // The selected line is kept inside the window.
        if(selected < top) top = selected;

        if(selected >= top + LINES) top = selected - LINES + 1;

        draw(top, selected);

        // A key with no character, as the arrows, comes as a 0 and then its scan code.
        int64_t key = dos64_console_read(0);
        node   *n   = lines[selected];

        if(key == ESC) break;

        if(key == ENTER)
        {
            chosen = n;
            break;
        }

        if(key != 0 && key != 0xE0) continue;

        switch(dos64_console_read(0))
        {
            case 0x48:  // Up
                if(selected) selected--;
                break;
            case 0x50:  // Down
                selected++;
                break;
            case 0x49:  // PgUp
                selected = selected > LINES ? selected - LINES : 0;
                break;
            case 0x51:  // PgDn
                selected += LINES;
                break;
            case 0x47:  // Home
                selected = 0;
                break;
            case 0x4F:  // End
                selected = line_count - 1;
                break;
            case 0x4D:  // Right: open it, reading its subdirectories the first time
                if(!n->read) read_children(n);

                n->open = n->count > 0;
                break;
            case 0x4B:  // Left: close it, or go to its parent
                if(n->open)
                    n->open = 0;
                else if(n->parent)
                    for(size_t i = 0; i < line_count; i++)
                        if(lines[i] == n->parent) selected = i;
                break;
        }
    }

    // The screen and the cursor as they were. The tree's memory goes with the program.
    for(unsigned row = 0; row < ROWS; row++) dos64_video_write_cells(row, 0, saved[row], COLUMNS);

    dos64_video_cursor_shape(shape >> 8, shape & 0xFF, 0);
    dos64_video_set_cursor(cursor_row, cursor_column, 0);

    if(chosen) printf("%s\n", chosen->path);

    return 0;
}