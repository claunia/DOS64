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
 * @file list.c
 * @brief COMMAND.COM's LIST: shows files, or what is piped to it, full screen.
 *
 * The text scrolls by line, page and column, wrapped with /W or in hexadecimal with /X. F, N, Ctrl-F and Ctrl-N search,
 * with 4DOS wildcards unless the text is in back quotes, and show what was found highlighted; the text is kept for the
 * next search and the next LIST. Lines end at CR or LF, whichever the file uses, or after 511 characters.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/search.h>

#include "command.h"

#define MAX_NAMES   64
#define WIDE_LINE   (TEXT_LINE_MAX * 8 + 1)
#define HEX_PER_ROW 16

enum
{
    LIST_NEXT,
    LIST_PREVIOUS,
    LIST_QUIT,
    LIST_DELETED
};

// The last search, kept for the next LIST.
static char          search_text[128];
static unsigned char search_bytes[64];
static size_t        search_bytes_length;
static bool          search_in_hex;

typedef struct
{
    bool     high_off, wrap, hex;
    unsigned tab;

    const char *path;  ///< NULL for standard input.
    char       *data;
    size_t      length;
    text_line  *lines;
    size_t      count;

    size_t   top;     ///< The first line shown, or row of 16 bytes in hexadecimal.
    size_t   column;  ///< How far the text is scrolled to the left.
    long     found;   ///< The line, or offset in hexadecimal, of the last match; -1 for none.
    unsigned columns, rows;
    uint8_t  normal, bar, highlight;
} list_view;

// ----- Drawing

static void put_row(unsigned row, const char *text, const uint8_t *attributes, uint8_t attribute, unsigned columns)
{
    uint16_t cells[256];

    if(columns > 256) columns = 256;

    size_t length = strlen(text);

    for(unsigned c = 0; c < columns; c++)
        cells[c] = (uint16_t)((uint8_t)(c < length ? text[c] : ' ') |
                              (attributes && c < length ? attributes[c] : attribute) << 8);

    dos64_video_write_cells(row, 0, cells, columns);
}

/** Whether a search is set. */
static bool searching(void) { return search_in_hex ? search_bytes_length > 0 : search_text[0] != '\0'; }

/** The search pattern and its flags: back quotes make the text literal. */
static const char *search_pattern(size_t *length, unsigned *flags)
{
    static char pattern[sizeof(search_text)];

    if(search_in_hex)
    {
        *length = search_bytes_length;
        *flags  = SHELL_SEARCH_CASE | SHELL_SEARCH_LITERAL;
        return (const char *)search_bytes;
    }

    const char *text = search_text;

    *flags = 0;

    if(*text == '`')
    {
        text++;
        *flags = SHELL_SEARCH_LITERAL;
    }

    snprintf(pattern, sizeof(pattern), "%s", text);
    *length = strlen(pattern);

    if(*flags && *length && pattern[*length - 1] == '`') pattern[--*length] = '\0';

    return pattern;
}

/** A line as shown: tabs made blanks, the high bit taken off with /H; what matches the search marked. */
static size_t expand_line(const list_view *v, const text_line *l, char *out, uint8_t *marks, size_t size)
{
    size_t n = 0;

    for(size_t i = 0; i < l->length && n + 1 < size; i++)
    {
        unsigned char c = (unsigned char)v->data[l->start + i];

        if(v->high_off) c &= 0x7F;

        if(c == '\t')
        {
            do out[n++] = ' ';
            while(n % v->tab && n + 1 < size);

            continue;
        }

        out[n++] = c ? (char)c : ' ';
    }

    out[n] = '\0';
    memset(marks, 0, n);

    if(!search_in_hex && searching())
    {
        size_t      pattern_length, found;
        unsigned    flags;
        const char *pattern = search_pattern(&pattern_length, &flags);

        for(size_t from = 0; from < n;)
        {
            long at = shell_search(pattern, pattern_length, out + from, n - from, flags, &found);

            if(at < 0) break;

            memset(marks + from + at, 1, found);
            from += (size_t)at + (found ? found : 1);
        }
    }

    return n;
}

static void draw_bar(list_view *v)
{
    char     left[PATH_BYTES + 16], right[64], text[512];
    unsigned percent;

    if(v->hex)
    {
        size_t rows_all = (v->length + HEX_PER_ROW - 1) / HEX_PER_ROW, last = v->top + v->rows - 1;

        percent = rows_all ? (unsigned)((last > rows_all ? rows_all : last) * 100 / rows_all) : 100;
        snprintf(right, sizeof(right), "  Offset %08zX  %3u%% ", v->top * HEX_PER_ROW, percent);
    }
    else
    {
        size_t last = v->top + v->rows - 1;

        percent = v->count ? (unsigned)((last > v->count ? v->count : last) * 100 / v->count) : 100;
        snprintf(right, sizeof(right), "  Col %-4zu Line %-9zu %3u%% ", v->column + 1, v->top + 1, percent);
    }

    // The name as DIR lists it, by its alias where the code page does not spell it, in the bytes the cells take.
    char listed[LISTED_BYTES], shown[LISTED_BYTES];

    snprintf(left, sizeof(left), " %s",
             v->path ? screen_text(listed_given_path(v->path, listed, sizeof(listed)), shown, sizeof(shown)) : "STDIN");

    // The name, the keys, and where the view is, at the right edge.
    size_t right_length = strlen(right), room = v->columns > right_length ? v->columns - right_length : 0;

    snprintf(text, sizeof(text), "%-24.24s  F1 Help  Keys: BFGHINPWX", left);

    size_t n = strlen(text);

    if(n > room) n = room;

    memset(text + n, ' ', room - n);
    snprintf(text + room, sizeof(text) - room, "%s", right);
    put_row(0, text, NULL, v->bar, v->columns);
}

static void draw_text(list_view *v)
{
    char     wide[WIDE_LINE];
    uint8_t  marks[WIDE_LINE], attributes[256];
    unsigned row = 1;

    for(size_t i = v->top; row < v->rows; i++)
    {
        if(i >= v->count)
        {
            put_row(row++, "", NULL, v->normal, v->columns);
            continue;
        }

        size_t n = expand_line(v, &v->lines[i], wide, marks, sizeof(wide));

        // Wrapped, a line takes as many rows as it needs; else it scrolls sideways.
        for(size_t from = v->wrap ? 0 : v->column; row < v->rows;)
        {
            char     text[257];
            unsigned shown = 0;

            for(; shown < v->columns && shown < 256 && from + shown < n; shown++)
            {
                text[shown]       = wide[from + shown];
                attributes[shown] = marks[from + shown] ? v->highlight : v->normal;
            }

            text[shown] = '\0';
            put_row(row++, text, attributes, v->normal, v->columns);

            from += v->columns;

            if(!v->wrap || from >= n) break;
        }
    }
}

static void draw_hex(list_view *v)
{
    for(unsigned row = 1; row < v->rows; row++)
    {
        size_t offset = (v->top + row - 1) * HEX_PER_ROW;
        char   text[128];

        if(offset >= v->length)
        {
            put_row(row, "", NULL, v->normal, v->columns);
            continue;
        }

        int n = snprintf(text, sizeof(text), "%08zX  ", offset);

        for(size_t i = 0; i < HEX_PER_ROW; i++)
        {
            if(offset + i < v->length)
                n += snprintf(text + n, sizeof(text) - (size_t)n, "%02X ", (unsigned char)v->data[offset + i]);
            else
                n += snprintf(text + n, sizeof(text) - (size_t)n, "   ");

            if(i == 7) text[n++] = ' ';
        }

        text[n++] = ' ';

        for(size_t i = 0; i < HEX_PER_ROW && offset + i < v->length; i++)
        {
            unsigned char c = (unsigned char)v->data[offset + i];

            if(v->high_off) c &= 0x7F;

            text[n++] = c < ' ' ? '.' : (char)c;
        }

        text[n] = '\0';

        // The bytes found, highlighted.
        uint8_t attributes[128];

        memset(attributes, v->normal, sizeof(attributes));

        if(v->found >= 0 && search_in_hex)
            for(size_t i = 0; i < HEX_PER_ROW; i++)
                if(offset + i >= (size_t)v->found && offset + i < (size_t)v->found + search_bytes_length)
                {
                    size_t at = 10 + i * 3 + (i > 7);

                    attributes[at] = attributes[at + 1]      = v->highlight;
                    attributes[10 + HEX_PER_ROW * 3 + 2 + i] = v->highlight;
                }

        put_row(row, text, attributes, v->normal, v->columns);
    }
}

static void draw(list_view *v)
{
    draw_bar(v);

    if(v->hex)
        draw_hex(v);
    else
        draw_text(v);
}

// ----- Prompts on the status bar

static int read_key(int *scan)
{
    int key = (int)(dos64_console_read(0) & 0xFF);

    *scan = key ? 0 : (int)(dos64_console_read(0) & 0xFF);
    return key;
}

/** Asks @p question on the status bar and reads a line; false for Esc or nothing. */
static bool prompt(list_view *v, const char *question, char *out, size_t size)
{
    size_t length = 0;

    out[0] = '\0';
    dos64_video_cursor_shape(13, 14, 0);

    for(;;)
    {
        char text[300];
        int  scan;

        snprintf(text, sizeof(text), " %s%s", question, out);
        put_row(0, text, NULL, v->bar, v->columns);
        dos64_video_set_cursor(0, (unsigned)strlen(text) < v->columns ? (unsigned)strlen(text) : v->columns - 1, 0);

        int key = read_key(&scan);

        if(key == '\r') break;

        if(key == 27 || key == 3)
        {
            length = 0;
            break;
        }

        if(key == '\b' && length)
            out[--length] = '\0';
        else if(key >= ' ' && length + 1 < size && length + 1 < v->columns - strlen(question) - 2)
        {
            out[length++] = (char)key;
            out[length]   = '\0';
        }
    }

    out[length] = '\0';
    dos64_video_cursor_shape(0, 0, 1);
    return length > 0;
}

/** Asks @p question on the status bar for one of @p choices; 0 for Esc. */
static char ask(list_view *v, const char *question, const char *choices)
{
    char text[200];

    snprintf(text, sizeof(text), " %s", question);
    put_row(0, text, NULL, v->bar, v->columns);

    for(;;)
    {
        int scan, key = toupper(read_key(&scan));

        if(key == 27 || key == 3) return 0;
        if(key && strchr(choices, key)) return (char)key;
    }
}

/** Shows @p text on the status bar until a key is pressed. */
static void message(list_view *v, const char *text)
{
    char line[300];
    int  scan;

    snprintf(line, sizeof(line), " %s", text);
    put_row(0, line, NULL, v->bar, v->columns);
    out_write("\a", 1);
    read_key(&scan);
}

// ----- Commands

/** Finds the search from line @p from, forward or back; whether it was found, the view moved to it. */
static bool find(list_view *v, long from, bool back)
{
    size_t      pattern_length;
    unsigned    flags;
    const char *pattern = search_pattern(&pattern_length, &flags);

    if(!pattern_length) return false;

    if(search_in_hex || v->hex)
    {
        // Bytes, or text, in the whole file: hexadecimal shows offsets.
        size_t start = from < 0 ? 0 : (size_t)from, found;
        long   at;

        if(back)
            at = shell_search(pattern, pattern_length, v->data, start > v->length ? v->length : start,
                              flags | SHELL_SEARCH_LAST, &found);
        else
        {
            at = start < v->length
                     ? shell_search(pattern, pattern_length, v->data + start, v->length - start, flags, &found)
                     : -1;

            if(at >= 0) at += (long)start;
        }

        if(at < 0) return false;

        if(v->hex)
        {
            v->found = at;
            v->top   = (size_t)at / HEX_PER_ROW;
            return true;
        }

        // Back to lines: the one holding the offset.
        for(size_t i = 0; i < v->count; i++)
            if(v->lines[i].start + v->lines[i].length >= (size_t)at)
            {
                v->found = (long)i;
                v->top   = i;
                return true;
            }

        return false;
    }

    char    wide[WIDE_LINE];
    uint8_t marks[WIDE_LINE];

    for(long i = from; i >= 0 && i < (long)v->count; i += back ? -1 : 1)
    {
        size_t n = expand_line(v, &v->lines[i], wide, marks, sizeof(wide));

        if(shell_search(pattern, pattern_length, wide, n, flags, NULL) >= 0)
        {
            v->found = i;
            v->top   = (size_t)i;
            return true;
        }
    }

    return false;
}

static void search(list_view *v, bool back, bool again)
{
    if(!again)
    {
        char text[sizeof(search_text)];

        search_in_hex = false;

        if(v->hex && ask(v, "Hexadecimal search (Y/N)? ", "YN") == 'Y')
        {
            if(!prompt(v, "Hex bytes: ", text, sizeof(text))) return;

            long count = shell_search_hex(text, search_bytes, sizeof(search_bytes));

            if(count <= 0)
            {
                message(v, "Not hexadecimal");
                return;
            }

            search_bytes_length = (size_t)count;
            search_in_hex       = true;
        }
        else
        {
            if(!prompt(v, back ? "Find backward: " : "Find: ", text, sizeof(text))) return;

            snprintf(search_text, sizeof(search_text), "%s", text);
        }

        v->found = -1;
    }

    if(!searching()) return;

    long from;

    if(v->hex || search_in_hex)
        from = again && v->found >= 0 ? v->found + (back ? 0 : 1) : back ? (long)v->length : 0;
    else if(again && v->found >= 0)
        from = v->found + (back ? -1 : 1);
    else
        from = back ? (long)v->count - 1 : (long)v->top;

    if(!find(v, from, back)) message(v, "Not found");
}

static void go_to(list_view *v)
{
    char text[32];

    if(!prompt(v, v->hex ? "Hex offset: " : "Line: ", text, sizeof(text))) return;

    if(v->hex)
        v->top = strtoull(text, NULL, 16) / HEX_PER_ROW;
    else
    {
        long line = atol(text);

        v->top = line > 1 ? (size_t)line - 1 : 0;
    }
}

static void information(list_view *v)
{
    char lines[5][LISTED_BYTES + 32];
    int  count = 0;

    if(!v->path)
        snprintf(lines[count++], sizeof(lines[0]), "LIST is showing what was piped to it.");
    else
    {
        dos64_find_data data;
        char            full[LISTED_BYTES], description[128];
        int64_t         handle = dos64_find_first(v->path, 0x37, &data);

        if(handle >= 0) dos64_find_close(handle);

        listed_path(v->path, full, sizeof(full));

        if(!description_get(v->path, description, sizeof(description))) description[0] = '\0';

        char shown[LISTED_BYTES];

        // In the code page's bytes, as the cells take them.
        snprintf(lines[count++], sizeof(lines[0]), "File:        %s", screen_text(full, shown, sizeof(shown)));
        snprintf(lines[count++], sizeof(lines[0]), "Description: %.55s", description);
        snprintf(lines[count++], sizeof(lines[0]), "Size:        %zu bytes", v->length);

        if(handle >= 0)
        {
            const dos64_time *t = &data.info.modified;

            snprintf(lines[count++], sizeof(lines[0]), "Last write:  %02u-%02u-%04u  %02u:%02u:%02u", t->month, t->day,
                     t->year, t->hour, t->minute, t->second);
        }
    }

    popup    w;
    unsigned width = v->columns - 10, height = (unsigned)count;
    int      scan;

    if(!popup_open(&w, " Information ", (v->rows - height) / 2, 5, height, width, v->bar)) return;

    for(int i = 0; i < count; i++)
        for(unsigned c = 0; c < width; c++)
            popup_put(w.top + (unsigned)i, w.left + c, c < strlen(lines[i]) ? lines[i][c] : ' ', v->bar);

    read_key(&scan);
    popup_close(&w);
}

/** Writes the file, or the page shown, to @p file as it is shown. */
static void write_view(list_view *v, FILE *file, bool page)
{
    if(!v->hex && !page)
    {
        fwrite(v->data, 1, v->length, file);
        return;
    }

    char    wide[WIDE_LINE];
    uint8_t marks[WIDE_LINE];

    if(v->hex)
    {
        size_t from = page ? v->top : 0, to = page ? v->top + v->rows - 1 : (v->length + 15) / 16;

        for(size_t row = from; row < to && row * HEX_PER_ROW < v->length; row++)
        {
            fprintf(file, "%08zX ", row * HEX_PER_ROW);

            for(size_t i = 0; i < HEX_PER_ROW && row * HEX_PER_ROW + i < v->length; i++)
                fprintf(file, " %02X", (unsigned char)v->data[row * HEX_PER_ROW + i]);

            fprintf(file, "\r\n");
        }

        return;
    }

    for(size_t i = v->top; i < v->count && i < v->top + v->rows - 1; i++)
    {
        expand_line(v, &v->lines[i], wide, marks, sizeof(wide));
        fprintf(file, "%s\r\n", wide);
    }
}

static void print(list_view *v)
{
    char choice = ask(v, "Print the file or the page (F/P)? ", "FP");

    if(!choice) return;

    FILE *printer = fopen("PRN", "wb");

    if(!printer)
    {
        message(v, "There is no printer");
        return;
    }

    write_view(v, printer, choice == 'P');
    fclose(printer);
}

static void save(list_view *v)
{
    char name[PATH_BYTES];

    if(!prompt(v, "Save as: ", name, sizeof(name))) return;

    if(dos64_get_attributes(name) >= 0 && ask(v, "The file exists. Replace it (Y/N)? ", "YN") != 'Y') return;

    FILE *file = fopen(name, "wb");

    if(!file || fwrite(v->data, 1, v->length, file) != v->length) message(v, "Can't write the file");

    if(file) fclose(file);
}

static void tab_size(list_view *v)
{
    char text[8];

    if(!prompt(v, "Tab size (1-16): ", text, sizeof(text))) return;

    int size = atoi(text);

    if(size >= 1 && size <= 16) v->tab = (unsigned)size;
}

/** The last top that still fills the screen. */
static size_t last_top(const list_view *v)
{
    size_t rows_all = v->hex ? (v->length + HEX_PER_ROW - 1) / HEX_PER_ROW : v->count, page = v->rows - 1;

    if(v->wrap && !v->hex) return rows_all ? rows_all - 1 : 0;

    return rows_all > page ? rows_all - page : 0;
}

/** Shows the file loaded in @p v until the user goes on: LIST_NEXT, LIST_PREVIOUS, LIST_QUIT or LIST_DELETED. */
static int view(list_view *v)
{
    size_t page = v->rows - 1;

    for(;;)
    {
        if(v->top > last_top(v)) v->top = last_top(v);

        draw(v);

        int scan, key = read_key(&scan);

        switch(key ? toupper(key) : -scan)
        {
            case 27:
                return LIST_NEXT;
            case 3:
                return LIST_QUIT;
            case -0x76:
                return LIST_NEXT;
            case -0x84:
            case 'B':
                return LIST_PREVIOUS;
            case ' ':
            case -0x51:
                v->top += page;
                break;
            case -0x49:
                v->top = v->top > page ? v->top - page : 0;
                break;
            case -0x47:
                v->top    = 0;
                v->column = 0;
                break;
            case -0x4F:
                v->top = last_top(v);
                break;
            case -0x48:
                v->top = v->top ? v->top - 1 : 0;
                break;
            case -0x50:
                v->top++;
                break;
            case -0x4B:
                v->column = v->column > 8 ? v->column - 8 : 0;
                break;
            case -0x4D:
                v->column += v->wrap ? 0 : 8;
                break;
            case -0x73:
                v->column = v->column > 40 ? v->column - 40 : 0;
                break;
            case -0x74:
                v->column += v->wrap ? 0 : 40;
                break;
            case -0x3B:
                // F1: the system's help, then the file again.
                system_help("LIST");
                break;
            case -0x53:
                if(v->path && ask(v, "Delete this file (Y/N)? ", "YN") == 'Y')
                {
                    if(remove(v->path) == 0)
                    {
                        description_remove(v->path);
                        return LIST_DELETED;
                    }

                    message(v, "Can't delete the file");
                }

                break;
            case -0x52:
                save(v);
                break;
            case '\t':
                tab_size(v);
                break;
            case 'F':
                search(v, false, false);
                break;
            case 'F' - 64:
                search(v, true, false);
                break;
            case 'N':
                search(v, false, true);
                break;
            case 'N' - 64:
                search(v, true, true);
                break;
            case 'G':
                go_to(v);
                break;
            case 'H':
                v->high_off = !v->high_off;
                break;
            case 'I':
                information(v);
                break;
            case 'P':
                print(v);
                break;
            case 'W':
                v->wrap   = !v->wrap;
                v->column = 0;
                break;
            case 'X':
                // The same place, in the other mode.
                if(v->hex)
                {
                    size_t offset = v->top * HEX_PER_ROW;

                    v->top = 0;

                    for(size_t i = 0; i < v->count && v->lines[i].start <= offset; i++) v->top = i;
                }
                else
                    v->top = v->top < v->count ? v->lines[v->top].start / HEX_PER_ROW : 0;

                v->hex   = !v->hex;
                v->found = -1;
                break;
            default:
                break;
        }
    }
}

// ----- The command

typedef struct
{
    char **paths;
    size_t count, capacity;
} path_list;

static bool add_path(void *context, const char *path, const dos64_find_data *data)
{
    path_list *list = context;

    if(data->info.attributes & DOS64_ATTR_DIRECTORY) return true;

    if(list->count == list->capacity)
    {
        size_t capacity = list->capacity ? list->capacity * 2 : 16;
        char **bigger   = realloc(list->paths, capacity * sizeof(*bigger));

        if(!bigger) return false;

        list->paths    = bigger;
        list->capacity = capacity;
    }

    list->paths[list->count] = strdup(path);

    if(list->paths[list->count]) list->count++;

    return true;
}

static int cmd_list(const char *arguments)
{
    char           text[LINE_MAX_BYTES], storage[LINE_MAX_BYTES], description[128], first_search[128] = "";
    char          *argv[MAX_NAMES];
    shell_ranges   ranges;
    bool           has_ranges = false, standard_input = false, literal = false, reverse = false;
    file_selection selection = {0};
    list_view      v         = {0};

    if(!ranges_strip(arguments, text, sizeof(text), &ranges, &has_ranges)) return 1;

    if(has_ranges) selection.ranges = &ranges;

    selection.contents = true;
    v.tab              = 8;

    int argc = split_arguments(text, storage, sizeof(storage), argv, MAX_NAMES, false), names = 0;

    for(int i = 0; i < argc; i++)
    {
        const char *s = argv[i];

        if(*s != '/')
        {
            argv[names++] = argv[i];
            continue;
        }

        while(*s == '/')
            for(s++; *s && *s != '/';)
            {
                char letter = (char)toupper((unsigned char)*s++);

                switch(letter)
                {
                    case 'A':
                    {
                        char   attributes[16];
                        size_t n;

                        if(*s == ':') s++;

                        n = strspn(s, "-+rhsdaRHSDA");
                        snprintf(attributes, sizeof(attributes), "%.*s", (int)n, s);
                        s += n;

                        if(!n)
                            selection.hidden = true;
                        else if(shell_attribute_select(attributes, &selection.attributes))
                            selection.selected = true;
                        else
                        {
                            err_print("Invalid attribute \"%s\"\n", attributes);
                            return 1;
                        }

                        break;
                    }
                    case 'I':
                    case 'T':
                        if(*s == '"')
                        {
                            const char *end = strchr(s + 1, '"');
                            size_t      n   = end ? (size_t)(end - s - 1) : strlen(s + 1);

                            if(letter == 'I')
                            {
                                snprintf(description, sizeof(description), "%.*s", (int)n, s + 1);
                                selection.description = description;
                            }
                            else
                                snprintf(first_search, sizeof(first_search), "%.*s", (int)n, s + 1);

                            s += n + 1 + (end != NULL);
                        }
                        else if(letter == 'I')
                            literal = true;
                        else
                        {
                            snprintf(first_search, sizeof(first_search), "%s", s);
                            s += strlen(s);
                        }

                        break;
                    case 'H':
                        v.high_off = true;
                        break;
                    case 'R':
                        reverse = true;
                        break;
                    case 'S':
                        standard_input = true;
                        break;
                    case 'W':
                        v.wrap = true;
                        break;
                    case 'X':
                        v.hex = true;
                        break;
                    default:
                        err_print("Invalid option: /%c\n", s[-1]);
                        return 1;
                }
            }
    }

    // What is piped in is listed when there are no names.
    if(!names && !dos64_is_console(0)) standard_input = true;

    if(!names && !standard_input)
    {
        err_print("Usage: LIST [/A:-rhsda /H /I /I\"text\" /R /S /T\"text\" /W /X] [@file] file...\n");
        return 1;
    }

    path_list list = {0};

    for(int i = 0; i < names && !shell.interrupted; i++)
    {
        char  name[PATH_BYTES];
        char *out = name;

        for(const char *p = argv[i]; *p && out + 1 < name + sizeof(name); p++)
            if(*p != '"') *out++ = *p;

        *out = '\0';

        if(name[0] != '@' || !name[1])
        {
            if(!files_each(name, &selection, add_path, &list)) file_not_found(name);

            continue;
        }

        // @file: the names in it, one per line.
        FILE *file = fopen(name + 1, "r");
        char  line[LINE_MAX_BYTES];

        if(!file)
        {
            char shown[LISTED_BYTES];

            err_print("File not found \"%s\"\n", listed_given_path(name + 1, shown, sizeof(shown)));
            continue;
        }

        while(fgets(line, sizeof(line), file))
        {
            line[strcspn(line, "\r\n")] = '\0';
            line_to_utf8(line, sizeof(line));

            if(line[0]) files_each(line, &selection, add_path, &list);
        }

        fclose(file);
    }

    size_t shown = standard_input ? 1 : list.count;

    if(!shown)
    {
        free(list.paths);
        return 1;
    }

    // Keys come from the keyboard, even when the text comes from a pipe.
    int saved_input = -1, console = -1;

    if(!dos64_is_console(0))
    {
        saved_input = dos64_duplicate(0);
        console     = dos64_open("CON", DOS64_OPEN_READ_WRITE, 0);

        if(console >= 0 && saved_input >= 0)
        {
            int piped = dos64_duplicate(saved_input);

            dos64_redirect(console, 0);
            dos64_close(console);
            console = piped;
        }
    }

    screen_size(&v.columns, &v.rows);

    if(v.columns > 256) v.columns = 256;

    v.normal    = (uint8_t)(dos64_console_attribute(-1) & 0xFF);
    v.bar       = (uint8_t)(((v.normal & 0x0F) << 4 | v.normal >> 4) & 0x7F);
    v.highlight = v.bar;

    uint16_t *saved = malloc((size_t)v.columns * v.rows * sizeof(uint16_t));
    unsigned  row, column, shape = 0;

    dos64_video_get_cursor(0, &row, &column, &shape);

    if(saved)
        for(unsigned r = 0; r < v.rows; r++) dos64_video_read_cells(r, 0, saved + (size_t)r * v.columns, v.columns);

    dos64_video_cursor_shape(0, 0, 1);

    int code = 0;

    for(size_t i = 0; i < shown && !shell.interrupted;)
    {
        v.path   = standard_input ? NULL : list.paths[i];
        v.data   = v.path ? file_read_all(v.path, &v.length) : NULL;
        v.top    = 0;
        v.column = 0;
        v.found  = -1;

        if(!v.path)
        {
            // Standard input, read whole.
            size_t capacity = 4096;
            char   chunk[4096];
            long   got;

            v.length = 0;
            v.data   = malloc(capacity);

            while(v.data && (got = (long)dos64_read(console >= 0 ? console : 0, chunk, sizeof(chunk))) > 0)
            {
                if(v.length + (size_t)got > capacity)
                {
                    capacity     = (v.length + (size_t)got) * 2;
                    char *bigger = realloc(v.data, capacity);

                    if(!bigger) break;

                    v.data = bigger;
                }

                memcpy(v.data + v.length, chunk, (size_t)got);
                v.length += (size_t)got;
            }
        }

        if(!v.data)
        {
            code = 1;
            i++;
            continue;
        }

        v.lines = text_lines_split(v.data, v.length, &v.count);

        // /T searches the first file at once, from its end with /R.
        if(i == 0 && first_search[0])
        {
            snprintf(search_text, sizeof(search_text), "%s%s", literal ? "`" : "", first_search);
            search_in_hex = false;
            find(&v, reverse ? (long)v.count - 1 : 0, reverse);
            first_search[0] = '\0';
        }

        int next = view(&v);

        free(v.lines);
        free(v.data);

        if(next == LIST_QUIT) break;

        if(next == LIST_PREVIOUS)
        {
            if(i) i--;

            continue;
        }

        if(next == LIST_DELETED && !standard_input)
        {
            free(list.paths[i]);
            memmove(&list.paths[i], &list.paths[i + 1], (list.count - i - 1) * sizeof(char *));
            list.count--;
            shown--;
            continue;
        }

        i++;
    }

    if(saved)
    {
        for(unsigned r = 0; r < v.rows; r++) dos64_video_write_cells(r, 0, saved + (size_t)r * v.columns, v.columns);

        free(saved);
    }

    dos64_video_set_cursor(row, column, 0);
    dos64_video_cursor_shape(shape >> 8 & 0xFF, shape & 0xFF, 0);

    if(saved_input >= 0)
    {
        dos64_redirect(saved_input, 0);
        dos64_close(saved_input);
    }

    if(console >= 0) dos64_close(console);

    for(size_t i = 0; i < list.count; i++) free(list.paths[i]);

    free(list.paths);
    return code;
}

const builtin list_builtins[] = {
    {"LIST", cmd_list},
    {  NULL,     NULL},
};