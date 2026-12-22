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
 * @file help.c
 * @brief The help file read, its topics found by name and by the word under the cursor, and the way back (D333).
 *
 * The file, all numbers little-endian: "RBHLP1", 1Ah, 0; then nine 32-bit words: the topics, the names, the offsets of
 * the topics' table, the names' table and the text, the text's size, and the topics of the contents, the index and
 * Using Help. A topic is four words: its title's and its body's offsets in the text, its body's size, and flags
 * (RBH_TOPIC_*). A name is two: its offset in the text, upper case, and its topic; the names are sorted by their bytes.
 * Every string ends with a NUL. The body's format is internal.h's.
 */

#include "help/internal.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static uint32_t word_at(const uint8_t *p)
{ return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static const char magic[8] = {'R', 'B', 'H', 'L', 'P', '1', 0x1A, 0};

/** Whether the range [off, off + len) lies within size bytes. */
static bool within(uint32_t off, uint32_t len, size_t size) { return off <= size && len <= size - off; }

/** Whether a string at an offset of the text ends within it. */
static bool string_ok(const rbh_file *f, uint32_t off)
{ return off < f->text_size && memchr(f->text + off, 0, f->text_size - off); }

rbh_file *rbh_open(const void *data, size_t size)
{
    const uint8_t *d = data;
    if(size < 44 || memcmp(d, magic, 8) != 0) return NULL;
    uint32_t topics = word_at(d + 8), names = word_at(d + 12), topics_off = word_at(d + 16);
    uint32_t names_off = word_at(d + 20), text_off = word_at(d + 24), text_size = word_at(d + 28);
    if(topics == 0 || topics > 65535 || names > 1048576) return NULL;
    if(!within(topics_off, topics * 16, size) || !within(names_off, names * 8, size) ||
       !within(text_off, text_size, size))
        return NULL;
    rbh_file *f = calloc(1, sizeof *f);
    if(!f) return NULL;
    f->data  = malloc(size);
    f->topic = calloc(topics, sizeof *f->topic);
    f->name  = calloc(names ? names : 1, sizeof *f->name);
    if(!f->data || !f->topic || !f->name)
    {
        rbh_close(f);
        return NULL;
    }
    memcpy(f->data, data, size);
    f->text      = f->data + text_off;
    f->text_size = text_size;
    f->topics    = (int)topics;
    f->names     = (int)names;
    for(uint32_t i = 0; i < topics; i++)
    {
        const uint8_t *t = f->data + topics_off + i * 16;
        rbh_topic     *o = &f->topic[i];
        o->title         = word_at(t);
        o->body          = word_at(t + 4);
        o->size          = word_at(t + 8);
        o->flags         = word_at(t + 12);
        if(!string_ok(f, o->title) || !within(o->body, o->size, text_size))
        {
            rbh_close(f);
            return NULL;
        }
    }
    for(uint32_t i = 0; i < names; i++)
    {
        const uint8_t *n = f->data + names_off + i * 8;
        f->name[i].text  = word_at(n);
        f->name[i].topic = word_at(n + 4);
        if(!string_ok(f, f->name[i].text) || f->name[i].topic >= topics)
        {
            rbh_close(f);
            return NULL;
        }
    }
    for(int i = 0; i < 3; i++)
    {
        uint32_t t = word_at(d + 32 + 4 * i);
        if(t >= topics)
        {
            rbh_close(f);
            return NULL;
        }
        f->special[i] = (int)t;
    }
    return f;
}

void rbh_close(rbh_file *f)
{
    if(!f) return;
    free(f->data);
    free(f->topic);
    free(f->name);
    free(f);
}

int rbh_topics(const rbh_file *f) { return f->topics; }

const char *rbh_title(const rbh_file *f, int topic)
{
    if(topic < 0 || topic >= f->topics) return "";
    return (const char *)f->text + f->topic[topic].title;
}

bool rbh_is_keyword(const rbh_file *f, int topic)
{ return topic >= 0 && topic < f->topics && (f->topic[topic].flags & RBH_TOPIC_KEYWORD); }

int rbh_find(const rbh_file *f, const char *name)
{
    char   key[64];
    size_t n = strlen(name);
    while(n && name[n - 1] == ' ') n--;
    while(n && *name == ' ')
    {
        name++;
        n--;
    }
    if(n == 0 || n >= sizeof key) return -1;
    for(size_t i = 0; i < n; i++) key[i] = (char)toupper((unsigned char)name[i]);
    key[n] = 0;
    int lo = 0, hi = f->names - 1;
    while(lo <= hi)
    {
        int mid = (lo + hi) / 2;
        int c   = strcmp(key, (const char *)f->text + f->name[mid].text);
        if(c == 0) return (int)f->name[mid].topic;
        if(c < 0)
            hi = mid - 1;
        else
            lo = mid + 1;
    }
    return -1;
}

int rbh_special(const rbh_file *f, rbh_special_topic which) { return f->special[which]; }

int rbh_next(const rbh_file *f, int topic) { return topic + 1 >= f->topics ? 0 : topic + 1; }

int rbh_prev(const rbh_file *f, int topic) { return topic <= 0 ? f->topics - 1 : topic - 1; }

static bool word_char(char c) { return isalnum((unsigned char)c) || c == '.' || c == '_'; }

static bool suffix_char(char c) { return c == '$' || c == '%' || c == '&' || c == '!' || c == '#'; }

/** The word that covers column col, as [*start, *end); false when there is none there. */
static bool word_span(const char *line, int len, int col, int *start, int *end)
{
    if(col < 0 || col >= len || !(word_char(line[col]) || suffix_char(line[col]))) return false;
    int s = col, e = col;
    while(s > 0 && word_char(line[s - 1])) s--;
    if(!word_char(line[s]))
    {
        // On a suffix or a $ before a word: the word it belongs to.
        if(line[s] == '$' && s + 1 < len && word_char(line[s + 1]))
            e = s + 1;
        else if(s > 0 && word_char(line[s - 1]))
            return word_span(line, len, s - 1, start, end);
        else
            return false;
    }
    while(e < len && word_char(line[e])) e++;
    if(e < len && suffix_char(line[e])) e++;
    if(s > 0 && line[s - 1] == '$') s--;
    *start = s;
    *end   = e;
    return true;
}

/** The topic of line[s, e), joined to another word with one blank when given: -1 for none. */
static int find_span(const rbh_file *f, const char *line, int s, int e, int s2, int e2)
{
    char key[64];
    int  n = e - s;
    if(n <= 0 || n >= (int)sizeof key) return -1;
    memcpy(key, line + s, (size_t)n);
    if(s2 >= 0)
    {
        if(n + 1 + (e2 - s2) >= (int)sizeof key) return -1;
        key[n++] = ' ';
        memcpy(key + n, line + s2, (size_t)(e2 - s2));
        n += e2 - s2;
    }
    key[n] = 0;
    return rbh_find(f, key);
}

int rbh_lookup_at(const rbh_file *f, const char *line, int len, int col)
{
    if(col >= len) col = len - 1;
    if(col < 0) return -1;
    if(line[col] == '?') return rbh_find(f, "?");
    int s, e;
    if(!word_span(line, len, col, &s, &e))
    {
        // Just past a word, as the cursor is after typing it.
        if(col == 0 || !word_span(line, len, col - 1, &s, &e))
        {
            if(col > 0 && line[col - 1] == '?') return rbh_find(f, "?");
            return -1;
        }
    }
    // The word before and after it, with blanks between, for names of two words.
    int p = s;
    while(p > 0 && line[p - 1] == ' ') p--;
    int ps, pe;
    if(p < s && p > 0 && word_span(line, len, p - 1, &ps, &pe))
    {
        int t = find_span(f, line, ps, pe, s, e);
        if(t >= 0) return t;
    }
    int q = e;
    while(q < len && line[q] == ' ') q++;
    int ns, ne;
    if(q > e && word_span(line, len, q, &ns, &ne))
    {
        int t = find_span(f, line, s, e, ns, ne);
        if(t >= 0) return t;
    }
    int t = find_span(f, line, s, e, -1, -1);
    if(t >= 0) return t;
    if(e - s > 2 && toupper((unsigned char)line[s]) == 'F' && toupper((unsigned char)line[s + 1]) == 'N')
        return rbh_find(f, "FN");
    return -1;
}

void rbh_history_clear(rbh_history *h) { h->depth = 0; }

void rbh_history_push(rbh_history *h, rbh_place place)
{
    if(h->depth == RBH_HISTORY)
    {
        memmove(h->place, h->place + 1, sizeof h->place[0] * (RBH_HISTORY - 1));
        h->depth--;
    }
    h->place[h->depth++] = place;
}

bool rbh_history_back(rbh_history *h, rbh_place *place)
{
    if(h->depth == 0) return false;
    *place = h->place[--h->depth];
    return true;
}