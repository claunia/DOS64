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
 * @brief NET.CFG's Wi-Fi sections: the edits with which NET saves and forgets networks and CONFIGURE orders them, every
 * other line kept as it was (D296).
 */

#include <stdlib.h>
#include <string.h>

#include <wificfg/wificfg.h>

/** A text's lines, without their ends. */
typedef struct
{
    char **lines;
    size_t count, capacity;
    bool   crlf;   ///< Its lines end with CR LF.
    bool   final;  ///< Its last line has its end.
} lines;

/** Wipes a line, as it may hold a passphrase, and frees it. */
static void drop(char *line)
{
    for(volatile char *c = line; *c; c++) *c = 0;

    free(line);
}

/** Frees the lines, each wiped first, as they may hold passphrases. */
static void release(lines *t)
{
    for(size_t i = 0; i < t->count; i++) drop(t->lines[i]);

    free(t->lines);
    memset(t, 0, sizeof(*t));
}

/** Puts a copy of @p length bytes of @p line before line @p index. */
static bool insert(lines *t, size_t index, const char *line, size_t length)
{
    if(t->count == t->capacity)
    {
        size_t capacity = t->capacity ? t->capacity * 2 : 32;
        char **grown    = realloc(t->lines, capacity * sizeof(*grown));

        if(!grown) return false;

        t->lines    = grown;
        t->capacity = capacity;
    }

    char *copy = malloc(length + 1);

    if(!copy) return false;

    memcpy(copy, line, length);
    copy[length] = '\0';
    memmove(&t->lines[index + 1], &t->lines[index], (t->count - index) * sizeof(*t->lines));
    t->lines[index] = copy;
    t->count++;
    return true;
}

static bool insert_text(lines *t, size_t index, const char *line) { return insert(t, index, line, strlen(line)); }

/** Removes the lines from @p from to before @p to. */
static void remove_lines(lines *t, size_t from, size_t to)
{
    for(size_t i = from; i < to; i++) drop(t->lines[i]);

    memmove(&t->lines[from], &t->lines[to], (t->count - to) * sizeof(*t->lines));
    t->count -= to - from;
}

static bool split(lines *t, const char *text, size_t length)
{
    memset(t, 0, sizeof(*t));
    t->final = true;

    for(size_t at = 0; at < length;)
    {
        size_t end = at;

        while(end < length && text[end] != '\n') end++;

        size_t n = end - at;

        if(end < length && n && text[end - 1] == '\r')
        {
            n--;

            if(!t->count) t->crlf = true;
        }

        t->final = end < length;

        if(!insert(t, t->count, text + at, n))
        {
            release(t);
            return false;
        }

        at = end + 1;
    }

    if(!t->count) t->crlf = true;

    return true;
}

static char *join(const lines *t, size_t *length)
{
    const char *end  = t->crlf ? "\r\n" : "\n";
    size_t      size = 1, at = 0;

    for(size_t i = 0; i < t->count; i++) size += strlen(t->lines[i]) + 2;

    char *text = malloc(size);

    if(!text) return NULL;

    for(size_t i = 0; i < t->count; i++)
    {
        size_t n = strlen(t->lines[i]);

        memcpy(text + at, t->lines[i], n);
        at += n;

        if(i + 1 < t->count || t->final)
        {
            memcpy(text + at, end, strlen(end));
            at += strlen(end);
        }
    }

    text[at] = '\0';
    *length  = at;
    return text;
}

/** Whether line @p i starts a section: it has more than a comment, and is not indented. */
static bool section_start(const lines *t, size_t i)
{
    const char *line = t->lines[i];

    return line[0] != ' ' && line[0] != '\t' && wificfg_content(line, strlen(line)) > 0;
}

static bool wifi_section(const lines *t, size_t i)
{ return section_start(t, i) && wificfg_is_section(t->lines[i], wificfg_content(t->lines[i], strlen(t->lines[i]))); }

/** The line after the section of line @p start. */
static size_t section_end(const lines *t, size_t start)
{
    size_t end = start + 1;

    while(end < t->count && !section_start(t, end)) end++;

    return end;
}

/** Whether line @p i, in a section, is a Network line: its network in @p network when it reads. */
static bool network_line(const lines *t, size_t i, wificfg_network *network)
{
    size_t length = wificfg_content(t->lines[i], strlen(t->lines[i]));

    return wificfg_keyword(t->lines[i], length, "Network") && !wificfg_parse_network(t->lines[i], length, network);
}

/** The Bind of the section at @p start: false without one. */
static bool section_bind(const lines *t, size_t start, char driver[WIFICFG_DRIVER], uint8_t *number)
{
    for(size_t i = start + 1; i < section_end(t, start); i++)
    {
        size_t length = wificfg_content(t->lines[i], strlen(t->lines[i]));

        if(wificfg_keyword(t->lines[i], length, "Bind") && !wificfg_parse_bind(t->lines[i], length, driver, number))
            return true;
    }

    return false;
}

static bool same_driver(const char *a, const char *b)
{
    for(; *a && *b; a++, b++)
        if((*a >= 'a' && *a <= 'z' ? *a - 32 : *a) != (*b >= 'a' && *b <= 'z' ? *b - 32 : *b)) return false;

    return *a == *b;
}

/** The section the adapter joins: the one whose Bind names it, else the first without Bind; -1 for none. */
static long find_section(const lines *t, const char *driver, unsigned number)
{
    long general = -1;

    for(size_t i = 0; i < t->count; i++)
    {
        char    bound[WIFICFG_DRIVER];
        uint8_t n;

        if(!wifi_section(t, i)) continue;

        if(!section_bind(t, i, bound, &n))
        {
            if(general < 0) general = (long)i;
        }
        else if(driver && same_driver(bound, driver) && n == number)
            return (long)i;
    }

    return general;
}

static bool same_name(const wificfg_network *network, const uint8_t *ssid, size_t length)
{ return network->ssid_length == length && !memcmp(network->ssid, ssid, length); }

static bool blank_line(const char *line) { return line[strspn(line, " \t")] == '\0'; }

/** Takes the Wi-Fi section at @p start out when it keeps no line but blank ones, and blank lines left at the end. */
static bool drop_if_empty(lines *t, size_t start)
{
    size_t end = section_end(t, start);

    for(size_t i = start + 1; i < end; i++)
        if(!blank_line(t->lines[i])) return false;

    remove_lines(t, start, end);

    while(t->count && blank_line(t->lines[t->count - 1])) remove_lines(t, t->count - 1, t->count);

    return true;
}

/** The text of @p t, which is then freed. */
static char *finish(lines *t, size_t *result_length)
{
    char *text = join(t, result_length);

    release(t);
    return text;
}

/** Adds a section without Bind at the end, after a blank line: its line. */
static long add_section(lines *t)
{
    if(t->count && !blank_line(t->lines[t->count - 1]) && !insert_text(t, t->count, "")) return -1;

    if(!insert_text(t, t->count, "Wi-Fi")) return -1;

    return (long)t->count - 1;
}

unsigned wificfg_list(const char *text, size_t length, const char *driver, unsigned number, wificfg_network *networks,
                      unsigned max)
{
    lines    t;
    unsigned count = 0;

    if(!split(&t, text, length)) return 0;

    long start = find_section(&t, driver, number);

    if(start >= 0)
        for(size_t i = (size_t)start + 1; i < section_end(&t, (size_t)start); i++)
        {
            wificfg_network network;

            if(!network_line(&t, i, &network)) continue;

            if(count < max) networks[count] = network;

            count++;
        }

    release(&t);
    return count;
}

char *wificfg_save(const char *text, size_t length, const char *driver, unsigned number, const wificfg_network *network,
                   size_t *result_length)
{
    char  line[WIFICFG_LINE];
    lines t;

    if(!wificfg_format_network(network, line, sizeof(line)) || !split(&t, text, length)) return NULL;

    long start = find_section(&t, driver, number);

    if(start < 0) start = add_section(&t);

    bool done = start >= 0;

    if(done)
    {
        // After the section's last network, or else its last line that is not blank.
        size_t end = section_end(&t, (size_t)start), last = (size_t)start + 1, filled = last;
        long   same = -1;
        bool   any  = false;

        for(size_t i = (size_t)start + 1; i < end; i++)
        {
            wificfg_network n;

            if(network_line(&t, i, &n))
            {
                any  = true;
                last = i + 1;

                if(same < 0 && same_name(&n, network->ssid, network->ssid_length)) same = (long)i;
            }

            if(!blank_line(t.lines[i])) filled = i + 1;
        }

        if(same >= 0)
        {
            remove_lines(&t, (size_t)same, (size_t)same + 1);
            done = insert_text(&t, (size_t)same, line);
        }
        else
            done = insert_text(&t, any ? last : filled, line);
    }

    memset(line, 0, sizeof(line));

    if(!done)
    {
        release(&t);
        return NULL;
    }

    return finish(&t, result_length);
}

char *wificfg_forget(const char *text, size_t length, const uint8_t *ssid, size_t ssid_length, unsigned *removed,
                     size_t *result_length)
{
    lines t;

    *removed = 0;

    if(!split(&t, text, length)) return NULL;

    for(size_t start = 0; start < t.count; start++)
    {
        if(!wifi_section(&t, start)) continue;

        bool took = false;

        for(size_t i = start + 1; i < section_end(&t, start);)
        {
            wificfg_network n;

            if(network_line(&t, i, &n) && same_name(&n, ssid, ssid_length))
            {
                remove_lines(&t, i, i + 1);
                (*removed)++;
                took = true;
            }
            else
                i++;
        }

        if(took && drop_if_empty(&t, start)) start--;
    }

    return finish(&t, result_length);
}

char *wificfg_set_networks(const char *text, size_t length, const wificfg_network *networks, unsigned count,
                           size_t *result_length)
{
    lines t;

    if(!split(&t, text, length)) return NULL;

    long start = find_section(&t, NULL, 0);

    if(start < 0 && count) start = add_section(&t);

    if(start < 0 && count)
    {
        release(&t);
        return NULL;
    }

    if(start < 0) return finish(&t, result_length);

    // The networks go where the first was, or after the section's last line that is not blank.
    size_t end = section_end(&t, (size_t)start), at = (size_t)start + 1;
    long   first = -1;

    for(size_t i = (size_t)start + 1; i < end;)
    {
        wificfg_network n;

        if(network_line(&t, i, &n))
        {
            if(first < 0) first = (long)i;

            remove_lines(&t, i, i + 1);
            end--;
            continue;
        }

        if(!blank_line(t.lines[i])) at = i + 1;

        i++;
    }

    if(first >= 0) at = (size_t)first;

    for(unsigned k = 0; k < count; k++)
    {
        char line[WIFICFG_LINE];

        if(!wificfg_format_network(&networks[k], line, sizeof(line))) continue;

        bool done = insert_text(&t, at++, line);

        memset(line, 0, sizeof(line));

        if(!done)
        {
            release(&t);
            return NULL;
        }
    }

    if(!count) drop_if_empty(&t, (size_t)start);

    return finish(&t, result_length);
}