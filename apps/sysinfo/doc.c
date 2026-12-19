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
 * @file doc.c
 * @brief SYSINFO's documents, and their layout in lines.
 *
 * Names and their values line up in columns, as wide as the longest name of the run of pairs, up to a third of the
 * width; a value too long wraps under itself. Text wraps at blanks. A table's columns are as wide as their widest
 * cell, the last cut when they do not fit. A bar takes what its name and its text leave of the line.
 */

#include "doc.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COLUMNS_MAX 16
#define INDENT      2

void doc_init(doc *d) { memset(d, 0, sizeof(*d)); }

void doc_free(doc *d)
{
    for(size_t i = 0; i < d->count; i++)
    {
        free(d->items[i].name);
        free(d->items[i].value);
    }

    free(d->items);
    doc_init(d);
}

static char *copy(const char *text) { return text ? strdup(text) : NULL; }

static char *format_text(const char *format, va_list args)
{
    char    buffer[1024];
    va_list again;

    va_copy(again, args);

    int length = vsnprintf(buffer, sizeof(buffer), format, args);

    if(length < (int)sizeof(buffer))
    {
        va_end(again);
        return strdup(buffer);
    }

    char *text = malloc((size_t)length + 1);

    if(text) vsnprintf(text, (size_t)length + 1, format, again);

    va_end(again);
    return text;
}

static doc_item *add(doc *d, doc_kind kind)
{
    if(d->count == d->capacity)
    {
        size_t    capacity = d->capacity ? d->capacity * 2 : 64;
        doc_item *items    = realloc(d->items, capacity * sizeof(doc_item));

        if(!items) return NULL;

        d->items    = items;
        d->capacity = capacity;
    }

    doc_item *item = &d->items[d->count++];

    memset(item, 0, sizeof(*item));
    item->kind = kind;
    return item;
}

void doc_heading(doc *d, const char *title)
{
    doc_item *item = add(d, DOC_HEADING);

    if(item) item->name = copy(title);
}

void doc_pair(doc *d, const char *name, const char *format, ...)
{
    doc_item *item = add(d, DOC_PAIR);
    va_list   args;

    if(!item) return;

    va_start(args, format);
    item->name  = copy(name);
    item->value = format_text(format, args);
    va_end(args);
}

void doc_text(doc *d, const char *format, ...)
{
    doc_item *item = add(d, DOC_TEXT);
    va_list   args;

    if(!item) return;

    va_start(args, format);
    item->name = format_text(format, args);
    va_end(args);
}

void doc_table(doc *d, const char *headings)
{
    doc_item *item = add(d, DOC_TABLE);

    if(item) item->name = copy(headings);
}

void doc_row(doc *d, const char *format, ...)
{
    doc_item *item = add(d, DOC_ROW);
    va_list   args;

    if(!item) return;

    va_start(args, format);
    item->name = format_text(format, args);
    va_end(args);
}

void doc_bar(doc *d, const char *name, uint64_t amount, uint64_t maximum, const char *format, ...)
{
    doc_item *item = add(d, DOC_BAR);
    va_list   args;

    if(!item) return;

    va_start(args, format);
    item->name    = copy(name);
    item->value   = format_text(format, args);
    item->amount  = amount;
    item->maximum = maximum;
    va_end(args);
}

void doc_blank(doc *d) { add(d, DOC_BLANK); }

// ----- Layout

static doc_line *line(doc_lines *out, line_kind kind, const char *text, size_t length)
{
    if(out->count == out->capacity)
    {
        size_t    capacity = out->capacity ? out->capacity * 2 : 128;
        doc_line *lines    = realloc(out->lines, capacity * sizeof(doc_line));

        if(!lines) return NULL;

        out->lines    = lines;
        out->capacity = capacity;
    }

    doc_line *l = &out->lines[out->count++];

    memset(l, 0, sizeof(*l));
    l->kind = kind;
    l->text = malloc(length + 1);

    if(l->text)
    {
        memcpy(l->text, text, length);
        l->text[length] = '\0';
    }

    return l;
}

/** Writes @p text from @p indent, wrapped at blanks to @p width, the first line with @p first before it. */
static void wrap(doc_lines *out, line_kind kind, const char *first, int indent, const char *text, int width)
{
    char        buffer[512];
    int         room = width - indent > 8 ? width - indent : 8;
    const char *p    = text ? text : "";
    bool        once = true;

    do
    {
        int length = (int)strlen(p), take = length;

        if(take > room)
        {
            take = room;

            while(take > room / 2 && p[take] != ' ') take--;

            if(p[take] != ' ') take = room;
        }

        int n = snprintf(buffer, sizeof(buffer), "%-*.*s%.*s", indent, indent, once ? first : "", take, p);

        doc_line *l = line(out, kind, buffer, (size_t)(n < (int)sizeof(buffer) ? n : (int)sizeof(buffer) - 1));

        if(l) l->split = indent;

        p += take;

        while(*p == ' ') p++;

        once = false;
    } while(*p);
}

/** A cell of a row or of the headings: the text between tabs, its length. */
static const char *cell(const char *row, int index, int *length)
{
    for(int i = 0; row && i < index; i++)
    {
        row = strchr(row, '\t');

        if(row) row++;
    }

    if(!row)
    {
        *length = 0;
        return "";
    }

    const char *end = strchr(row, '\t');

    *length = end ? (int)(end - row) : (int)strlen(row);
    return row;
}

static int cells_of(const char *row)
{
    int count = 1;

    for(; *row; row++) count += *row == '\t';

    return count;
}

/** Lays out a table: its headings at @p items, its rows after it; returns the items it took. */
static size_t table(const doc_item *items, size_t count, int width, doc_lines *out)
{
    const char *headings = items[0].name ? items[0].name : "";
    int         columns = cells_of(headings), widths[COLUMNS_MAX] = {0};
    bool        right[COLUMNS_MAX] = {false};
    size_t      rows               = 1;

    if(columns > COLUMNS_MAX) columns = COLUMNS_MAX;

    while(rows < count && items[rows].kind == DOC_ROW) rows++;

    for(int c = 0; c < columns; c++)
    {
        int         length;
        const char *text = cell(headings, c, &length);

        right[c]  = length && text[0] == '>';
        widths[c] = length - right[c];

        for(size_t r = 1; r < rows; r++)
        {
            cell(items[r].name, c, &length);

            if(length > widths[c]) widths[c] = length;
        }
    }

    // The last columns give way when they do not fit.
    int total = INDENT;

    for(int c = 0; c < columns; c++) total += widths[c] + (c ? 2 : 0);

    for(int c = columns - 1; c >= 0 && total > width; c--)
    {
        int cut = total - width < widths[c] - 3 ? total - width : widths[c] - 3;

        if(cut > 0)
        {
            widths[c] -= cut;
            total -= cut;
        }
    }

    char buffer[1024];

    for(size_t r = 0; r < rows; r++)
    {
        const char *row = r ? items[r].name : headings;
        int         at  = snprintf(buffer, sizeof(buffer), "%*s", INDENT, "");

        for(int c = 0; c < columns && at < (int)sizeof(buffer) - 1; c++)
        {
            int         length;
            const char *text = cell(row, c, &length);

            if(!r && right[c]) text++, length--;

            if(length > widths[c]) length = widths[c];

            at += snprintf(buffer + at, sizeof(buffer) - (size_t)at, "%s%*s%.*s%*s", c ? "  " : "",
                           right[c] ? widths[c] - length : 0, "", length, text, right[c] ? 0 : widths[c] - length, "");
        }

        // No blanks at the end of a line.
        while(at > 0 && buffer[at - 1] == ' ') at--;

        line(out, r ? LINE_ROW : LINE_TABLE_HEADING, buffer, (size_t)at);
    }

    return rows;
}

/**
 * The width of the names of the run of pairs and bars from @p items, which line up together: the longest, up to a
 * third of the line.
 */
static int names_width(const doc_item *items, size_t count, int width)
{
    int longest = 0;

    for(size_t i = 0; i < count && (items[i].kind == DOC_PAIR || items[i].kind == DOC_BAR); i++)
    {
        int length = items[i].name ? (int)strlen(items[i].name) : 0;

        if(length > longest) longest = length;
    }

    return longest < width / 3 ? longest : width / 3;
}

void doc_layout(const doc *d, int width, doc_lines *out)
{
    char buffer[1024];
    int  names = -1;  ///< The names' width of the run of pairs and bars being laid out.

    memset(out, 0, sizeof(*out));

    for(size_t i = 0; i < d->count;)
    {
        const doc_item *item = &d->items[i];

        if(item->kind != DOC_PAIR && item->kind != DOC_BAR)
            names = -1;
        else if(names < 0)
            names = names_width(item, d->count - i, width);

        switch(item->kind)
        {
            case DOC_HEADING:
                if(out->count) line(out, LINE_BLANK, "", 0);

                line(out, LINE_HEADING, item->name, strlen(item->name));
                i++;
                break;
            case DOC_PAIR:
                for(; i < d->count && d->items[i].kind == DOC_PAIR; i++)
                {
                    snprintf(buffer, sizeof(buffer), "%*s%-*.*s  ", INDENT, "", names, names, d->items[i].name);
                    wrap(out, LINE_PAIR, buffer, INDENT + names + 2, d->items[i].value, width);
                }

                break;
            case DOC_TEXT:
                wrap(out, LINE_TEXT, "", INDENT, item->name, width);
                i++;
                break;
            case DOC_TABLE:
                i += table(item, d->count - i, width, out);
                break;
            case DOC_ROW:
                // A row without headings before it is a line of its own.
                wrap(out, LINE_ROW, "", INDENT, item->name, width);
                i++;
                break;
            case DOC_BAR:
            {
                // The run's bars are as long as each other: as the longest text leaves room for.
                int text = 0;

                for(size_t k = i; k < d->count && d->items[k].kind == DOC_BAR; k++)
                {
                    int length = d->items[k].value ? (int)strlen(d->items[k].value) : 0;

                    if(length > text) text = length;
                }

                for(; i < d->count && d->items[i].kind == DOC_BAR; i++)
                {
                    const doc_item *b     = &d->items[i];
                    int             split = INDENT + names + 2;
                    int             bar   = width - split - text - 1;
                    char            graph[256];

                    if(bar > 40) bar = 40;

                    if(bar < 4) bar = 4;

                    doc_bar_text(b->amount, b->maximum, bar, graph);

                    int n = snprintf(buffer, sizeof(buffer), "%*s%-*.*s  %s %s", INDENT, "", names, names, b->name,
                                     graph, b->value ? b->value : "");
                    doc_line *l = line(out, LINE_BAR, buffer, (size_t)(n < (int)sizeof(buffer) ? n : 0));

                    if(l)
                    {
                        l->split   = split;
                        l->width   = bar;
                        l->amount  = b->amount;
                        l->maximum = b->maximum;
                    }
                }

                break;
            }
            case DOC_BLANK:
                line(out, LINE_BLANK, "", 0);
                i++;
                break;
        }
    }
}

void doc_lines_free(doc_lines *lines)
{
    for(size_t i = 0; i < lines->count; i++) free(lines->lines[i].text);

    free(lines->lines);
    memset(lines, 0, sizeof(*lines));
}

void doc_bar_text(uint64_t amount, uint64_t maximum, int width, char *out)
{
    uint64_t done = maximum ? (amount > maximum ? maximum : amount) * (uint64_t)width / maximum : 0;

    for(int i = 0; i < width; i++) out[i] = (uint64_t)i < done ? '#' : '.';

    out[width] = '\0';
}