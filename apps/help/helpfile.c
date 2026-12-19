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
 * @file helpfile.c
 * @brief Reading HELP.HLP (D193).
 */

#include "helpfile.h"

#include <stdlib.h>
#include <string.h>

static const char signature[] = "DOS64 HELP 1";

static int upper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

static bool same_name(const char *a, const char *b)
{
    for(; *a && upper(*a) == upper(*b); a++, b++) {}

    return !*a && !*b;
}

static bool starts(const char *line, const char *word) { return !strncmp(line, word, strlen(word)); }

static bool grow(void **array, size_t count, size_t *capacity, size_t size)
{
    if(count < *capacity) return true;

    size_t larger = *capacity ? *capacity * 2 : 64;
    void  *more   = realloc(*array, larger * size);

    if(!more) return false;

    *array    = more;
    *capacity = larger;
    return true;
}

/** Splits @p text, @p length bytes, into lines ending at LF or CR LF, terminated in place. */
static bool split_lines(help_book *book, char *text, size_t length)
{
    size_t capacity = 0;
    char  *start    = text;

    for(size_t i = 0; i <= length; i++)
    {
        if(i < length && text[i] != '\n') continue;

        size_t end = i;

        if(end > (size_t)(start - text) && text[end - 1] == '\r') end--;

        text[end] = '\0';

        if(i == length && start == text + length) break;

        if(!grow((void **)&book->lines, book->line_count, &capacity, sizeof(char *))) return false;

        book->lines[book->line_count++] = start;
        start                           = text + i + 1;
    }

    return true;
}

/** Splits the names after ".topic " in place, upper case. */
static bool topic_names(help_topic *topic, char *names)
{
    size_t capacity = 0;

    for(char *p = names; *p;)
    {
        while(*p == ' ') p++;

        if(!*p) break;

        char *name = p;

        while(*p && *p != ' ') p++;

        if(*p) *p++ = '\0';

        for(char *c = name; *c; c++) *c = (char)upper(*c);

        if(!grow((void **)&topic->names, topic->name_count, &capacity, sizeof(char *))) return false;

        topic->names[topic->name_count++] = name;
    }

    return topic->name_count > 0;
}

bool help_parse(char *text, size_t length, help_book *book)
{
    memset(book, 0, sizeof(*book));
    book->text = text;

    if(length < sizeof(signature) - 1 || memcmp(text, signature, sizeof(signature) - 1) ||
       !split_lines(book, text, length))
    {
        help_free(book);
        return false;
    }

    size_t      topics_capacity = 0, pages_capacity = 0;
    help_topic *topic = NULL;

    // The lines of each page stay where they are; directive lines are left out of every page's range.
    for(size_t i = 1; i < book->line_count; i++)
    {
        char *line = book->lines[i];

        if(starts(line, ".topic "))
        {
            if(!grow((void **)&book->topics, book->topic_count, &topics_capacity, sizeof(help_topic)))
            {
                help_free(book);
                return false;
            }

            topic = &book->topics[book->topic_count++];
            memset(topic, 0, sizeof(*topic));
            pages_capacity = 0;

            if(!topic_names(topic, line + 7))
            {
                help_free(book);
                return false;
            }

            topic->title = topic->names[0];
            continue;
        }

        if(!topic) continue;

        if(starts(line, ".title "))
        {
            topic->title = line + 7;
            continue;
        }

        bool new_page = starts(line, ".page ") || !topic->page_count;

        if(new_page)
        {
            if(!grow((void **)&topic->pages, topic->page_count, &pages_capacity, sizeof(help_page)))
            {
                help_free(book);
                return false;
            }

            help_page *page = &topic->pages[topic->page_count++];

            page->name  = starts(line, ".page ") ? line + 6 : "";
            page->first = starts(line, ".page ") ? i + 1 : i;
            page->count = 0;

            if(starts(line, ".page ")) continue;
        }

        topic->pages[topic->page_count - 1].count++;
    }

    // A topic with nothing but its title still has a main page, empty.
    for(size_t t = 0; t < book->topic_count; t++)
        if(!book->topics[t].page_count)
        {
            book->topics[t].pages = calloc(1, sizeof(help_page));

            if(!book->topics[t].pages)
            {
                help_free(book);
                return false;
            }

            book->topics[t].pages[0].name = "";
            book->topics[t].page_count    = 1;
        }

    return book->topic_count > 0;
}

void help_free(help_book *book)
{
    for(size_t t = 0; t < book->topic_count; t++)
    {
        free(book->topics[t].names);
        free(book->topics[t].pages);
    }

    free(book->topics);
    free(book->lines);
    free(book->text);
    memset(book, 0, sizeof(*book));
}

const help_topic *help_find(const help_book *book, const char *name)
{
    for(size_t t = 0; t < book->topic_count; t++)
        for(size_t n = 0; n < book->topics[t].name_count; n++)
            if(same_name(book->topics[t].names[n], name)) return &book->topics[t];

    return NULL;
}

size_t help_index(const help_book *book, const help_topic *topic) { return (size_t)(topic - book->topics); }

static bool name_char(char c)
{ return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '$' || c == '?' || c == '-'; }

size_t help_render(const help_book *book, size_t line, char *out, help_link *links)
{
    const char *in    = line < book->line_count ? book->lines[line] : "";
    size_t      count = 0;
    int         col   = 0;

    // Two dots at the start show one.
    if(in[0] == '.' && in[1] == '.') in++;

    while(*in && col < HELP_LINE_MAX - 1)
    {
        if(in[0] == '<' && in[1] == '<')
        {
            out[col++] = '<';
            in += 2;
            continue;
        }

        // <NAME>: a link, shown as written.
        if(in[0] == '<' && name_char(in[1]))
        {
            const char *end = in + 1;

            while(name_char(*end)) end++;

            if(*end == '>' && end - in - 1 < (int)sizeof(links->target) && col + (end - in) + 1 < HELP_LINE_MAX)
            {
                if(count < HELP_LINKS)
                {
                    links[count].column = col;
                    links[count].width  = (int)(end - in) + 1;
                    memcpy(links[count].target, in + 1, (size_t)(end - in - 1));
                    links[count].target[end - in - 1] = '\0';
                    count++;
                }

                memcpy(out + col, in, (size_t)(end - in) + 1);
                col += (int)(end - in) + 1;
                in = end + 1;
                continue;
            }
        }

        out[col++] = *in++;
    }

    out[col] = '\0';
    return count;
}