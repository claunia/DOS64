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
 * @file vdmini.c
 * @brief VDM.INI's memory settings, and HIMEM's, EMM386's and DPMS's command lines that change them.
 */

#include "vdmini/vdmini.h"

#include <ctype.h>
#include <string.h>

// ----- Lines

/** A line of the file: where it starts, where its text ends, and where the next one starts. */
typedef struct line
{
    size_t start, end, next;
} line;

static bool next_line(const char *text, size_t length, size_t *at, line *out)
{
    if(*at >= length) return false;

    size_t end = *at;

    while(end < length && text[end] != '\n') end++;

    out->start = *at;
    out->next  = end < length ? end + 1 : end;
    out->end   = end > *at && text[end - 1] == '\r' ? end - 1 : end;
    *at        = out->next;
    return true;
}

static size_t skip_blanks(const char *text, size_t at, size_t end)
{
    while(at < end && (text[at] == ' ' || text[at] == '\t')) at++;

    return at;
}

static size_t trim_end(const char *text, size_t start, size_t end)
{
    while(end > start && (text[end - 1] == ' ' || text[end - 1] == '\t')) end--;

    return end;
}

static bool same_word(const char *text, size_t start, size_t end, const char *word)
{
    size_t length = strlen(word);

    if(end - start != length) return false;

    for(size_t i = 0; i < length; i++)
        if(tolower((unsigned char)text[start + i]) != tolower((unsigned char)word[i])) return false;

    return true;
}

/** When the line is a section header, its name's bounds. */
static bool section_of(const char *text, const line *l, size_t *start, size_t *end)
{
    size_t at = skip_blanks(text, l->start, l->end);

    if(at == l->end || text[at] != '[') return false;

    size_t close = at + 1;

    while(close < l->end && text[close] != ']') close++;

    if(close == l->end) return false;

    *start = skip_blanks(text, at + 1, close);
    *end   = trim_end(text, *start, close);
    return true;
}

/** When the line is a setting, its name's bounds and where its value starts. */
static bool setting_of(const char *text, const line *l, size_t *start, size_t *end, size_t *value)
{
    size_t at = skip_blanks(text, l->start, l->end);

    if(at == l->end || text[at] == '#' || text[at] == ';' || text[at] == '[') return false;

    size_t equals = at;

    while(equals < l->end && text[equals] != '=') equals++;

    if(equals == l->end) return false;

    *start = at;
    *end   = trim_end(text, at, equals);
    *value = equals + 1;
    return *end > *start;
}

/** The value's bounds, from where it starts: blanks and a comment after it are left out. */
static void value_bounds(const char *text, const line *l, size_t value, size_t *start, size_t *end)
{
    *start = skip_blanks(text, value, l->end);
    *end   = trim_end(text, *start, l->end);
}

bool vdmini_get(const char *text, size_t length, const char *section, const char *name, char *value, size_t size)
{
    size_t at     = 0, s, e, v;
    bool   inside = false, found = false;
    line   l;

    while(next_line(text, length, &at, &l))
    {
        if(section_of(text, &l, &s, &e))
            inside = same_word(text, s, e, section);
        else if(inside && setting_of(text, &l, &s, &e, &v) && same_word(text, s, e, name))
        {
            size_t vs, ve;

            value_bounds(text, &l, v, &vs, &ve);

            if(size)
            {
                size_t n = ve - vs < size - 1 ? ve - vs : size - 1;

                memcpy(value, text + vs, n);
                value[n] = '\0';
            }

            found = true;
        }
    }

    return found;
}

// ----- Writing

typedef struct writer
{
    char  *out;
    size_t size, used;
    bool   full;
} writer;

static void put(writer *w, const char *text, size_t length)
{
    if(w->full || length > w->size - w->used)
    {
        w->full = true;
        return;
    }

    memcpy(w->out + w->used, text, length);
    w->used += length;
}

static void put_string(writer *w, const char *text) { put(w, text, strlen(text)); }

static void put_setting(writer *w, const char *name, const char *value)
{
    put_string(w, name);
    put_string(w, " = ");
    put_string(w, value);
}

size_t vdmini_set(const char *text, size_t length, const char *section, const char *name, const char *value, char *out,
                  size_t size)
{
    const char *newline = memchr(text, '\r', length) ? "\r\n" : "\n";
    size_t      at      = 0, s, e, v;
    bool        inside = false, seen_section = false, replaced = false;
    size_t      insert_after = 0;  // The end of the text of the line the setting goes after, plus one.
    line        l;

    // Where a new line would go: after the last setting of the section's last occurrence, or its header.
    while(next_line(text, length, &at, &l))
    {
        if(section_of(text, &l, &s, &e))
        {
            inside = same_word(text, s, e, section);

            if(inside)
            {
                seen_section = true;
                insert_after = l.end + 1;
            }
        }
        else if(inside && setting_of(text, &l, &s, &e, &v))
        {
            insert_after = l.end + 1;

            if(same_word(text, s, e, name)) replaced = true;
        }
    }

    writer w = {out, size, 0, false};

    at     = 0;
    inside = false;

    while(next_line(text, length, &at, &l))
    {
        if(section_of(text, &l, &s, &e))
            inside = same_word(text, s, e, section);
        else if(inside && replaced && setting_of(text, &l, &s, &e, &v) && same_word(text, s, e, name))
        {
            size_t vs, ve;

            value_bounds(text, &l, v, &vs, &ve);
            put(&w, text + l.start, (vs > v ? vs : v) - l.start);

            if(vs == v) put_string(&w, " ");

            put_string(&w, value);
            put(&w, text + ve, l.next - ve);
            continue;
        }

        put(&w, text + l.start, l.end - l.start);

        if(!replaced && seen_section && l.end + 1 == insert_after)
        {
            put_string(&w, newline);
            put_setting(&w, name, value);
        }

        put(&w, text + l.end, l.next - l.end);
    }

    if(!seen_section)
    {
        bool ends = length && text[length - 1] == '\n';

        if(length)
        {
            if(!ends) put_string(&w, newline);

            put_string(&w, newline);
        }

        put_string(&w, "[");
        put_string(&w, section);
        put_string(&w, "]");
        put_string(&w, newline);
        put_setting(&w, name, value);

        if(ends) put_string(&w, newline);
    }

    return w.full ? 0 : w.used;
}

// ----- State

static bool is_on(const char *value)
{
    static const char *const on[] = {"on", "true", "yes", "1", "enabled"};
    char                     lower[16];
    size_t                   i = 0;

    for(; value[i] && i < sizeof(lower) - 1; i++) lower[i] = (char)tolower((unsigned char)value[i]);

    lower[i] = '\0';

    for(size_t k = 0; k < sizeof(on) / sizeof(on[0]); k++)
        if(!strcmp(lower, on[k])) return true;

    return false;
}

static bool equals_word(const char *value, const char *word) { return same_word(value, 0, strlen(value), word); }

void vdmini_read(const char *text, size_t length, vdmini_state *state)
{
    char value[32];

    // DOSBox's defaults: XMS, UMBs and EMS without VCPI; DOS64's: the native DPMI host.
    state->xms       = !vdmini_get(text, length, "dos", "xms", value, sizeof(value)) || is_on(value);
    state->umb       = !vdmini_get(text, length, "dos", "umb", value, sizeof(value)) || is_on(value);
    state->ems       = true;
    state->vcpi      = false;
    state->dpmi_host = !vdmini_get(text, length, "dpmi", "host", value, sizeof(value)) || !equals_word(value, "off");

    if(vdmini_get(text, length, "dos", "ems", value, sizeof(value)))
    {
        state->ems  = !equals_word(value, "off") && !equals_word(value, "false") && !equals_word(value, "no");
        state->vcpi = equals_word(value, "emm386");
    }
}

size_t vdmini_apply(const char *text, size_t length, const vdmini_changes *changes, char *out, char *scratch,
                    size_t size)
{
    vdmini_state state;

    vdmini_read(text, length, &state);

    if(length > size) return 0;

    // Each change goes from one buffer to the other, the result ending in out.
    char       *from = scratch, *to = out;
    const char *names[4][2] = {
        { "dos",  "xms"},
        { "dos",  "umb"},
        { "dos",  "ems"},
        {"dpmi", "host"}
    };
    const char *values[4] = {NULL, NULL, NULL, NULL};

    memcpy(out, text, length);

    if(changes->xms != VDMINI_SAME) values[0] = changes->xms ? "on" : "off";
    if(changes->umb != VDMINI_SAME) values[1] = changes->umb ? "on" : "off";

    if(changes->ems != VDMINI_SAME || changes->vcpi != VDMINI_SAME)
    {
        bool ems  = changes->ems != VDMINI_SAME ? changes->ems == VDMINI_ON : state.ems;
        bool vcpi = changes->vcpi != VDMINI_SAME ? changes->vcpi == VDMINI_ON : state.vcpi;

        values[2] = !ems ? "off" : vcpi ? "emm386" : "on";
    }

    if(changes->dpmi_host != VDMINI_SAME) values[3] = changes->dpmi_host ? "native" : "off";

    for(int i = 0; i < 4; i++)
    {
        if(!values[i]) continue;

        char *swap = from;

        from   = to;
        to     = swap;
        length = vdmini_set(from, length, names[i][0], names[i][1], values[i], to, size);

        if(!length) return 0;
    }

    if(to != out) memcpy(out, to, length);

    return length;
}

// ----- Command lines

/** The next word of @p *arguments, separated by blanks: its bounds, or false at the end. */
static bool next_word(const char **arguments, const char **word, size_t *length)
{
    const char *at = *arguments;

    while(*at == ' ' || *at == '\t') at++;

    if(!*at) return false;

    *word = at;

    while(*at && *at != ' ' && *at != '\t') at++;

    *length    = (size_t)(at - *word);
    *arguments = at;
    return true;
}

static vdmini_result bad_word(const char *word, size_t length, char *bad, size_t size)
{
    if(size)
    {
        size_t n = length < size - 1 ? length : size - 1;

        memcpy(bad, word, n);
        bad[n] = '\0';
    }

    return VDMINI_BAD;
}

static void no_changes(vdmini_changes *changes)
{
    changes->xms = changes->umb = changes->ems = changes->vcpi = changes->dpmi_host = VDMINI_SAME;
    changes->weitek                                                                 = false;
}

/** The word's name: up to '=' or ':', without a leading '/' when @p slash allows one. */
static void name_of(const char *word, size_t length, bool slash, size_t *start, size_t *end)
{
    *start = slash && length && (word[0] == '/' || word[0] == '-') ? 1 : 0;
    *end   = *start;

    while(*end < length && word[*end] != '=' && word[*end] != ':') (*end)++;
}

static bool in_list(const char *word, size_t start, size_t end, const char *const *list)
{
    for(; *list; list++)
        if(same_word(word, start, end, *list)) return true;

    return false;
}

static bool is_help(const char *word, size_t length)
{ return length == 2 && (word[0] == '/' || word[0] == '-') && word[1] == '?'; }

vdmini_result vdmini_himem(const char *arguments, vdmini_changes *changes, char *bad, size_t size)
{
    // MS-DOS's HIMEM.SYS switches, about the A20 line, the machine and its memory: DOS64 does those itself.
    static const char *const accepted[] = {"A20CONTROL", "CPUCLOCK",  "EISA",    "HMAMIN",  "INT15", "MACHINE",
                                           "NUMHANDLES", "SHADOWRAM", "TESTMEM", "VERBOSE", "V",     NULL};
    const char              *word;
    size_t                   length, start, end;

    no_changes(changes);
    changes->xms = VDMINI_ON;

    while(next_word(&arguments, &word, &length))
    {
        if(is_help(word, length)) return VDMINI_HELP;

        if(word[0] != '/' && word[0] != '-') return bad_word(word, length, bad, size);

        name_of(word, length, true, &start, &end);

        if(same_word(word, start, end, "OFF") && end == length)
            changes->xms = VDMINI_OFF;
        else if(!in_list(word, start, end, accepted))
            return bad_word(word, length, bad, size);
    }

    return VDMINI_RUN;
}

static bool all_digits(const char *word, size_t start, size_t end)
{
    if(start == end) return false;

    for(size_t i = start; i < end; i++)
        if(!isdigit((unsigned char)word[i])) return false;

    return true;
}

static bool all_hex(const char *word, size_t start, size_t end)
{
    if(start == end) return false;

    for(size_t i = start; i < end; i++)
        if(!isxdigit((unsigned char)word[i])) return false;

    return true;
}

vdmini_result vdmini_emm386(const char *arguments, vdmini_changes *changes, char *bad, size_t size)
{
    // MS-DOS's EMM386.EXE device options: the page frame, the ranges it scans or leaves, the handles and alternate
    // register sets, and the like. The VDM lays its memory out itself, so they are accepted and change nothing.
    static const char *const valued[] = {"MIN", "FRAME", "X", "I", "B", "L", "A", "H", "D", "ROM", "WIN", NULL};
    static const char *const flags[]  = {"HIGHSCAN", "VERBOSE", "V", "NOHI", "NOMOVEXBDA", "ALTBOOT", NULL};
    const char              *word;
    size_t                   length, start, end;
    bool                     on = false, off = false, noems = false, novcpi = false, ram = false, device = false;

    no_changes(changes);

    while(next_word(&arguments, &word, &length))
    {
        if(is_help(word, length)) return VDMINI_HELP;

        name_of(word, length, true, &start, &end);

        const bool valued_word = end < length && word[end] == '=';
        const bool lone        = end == length;

        if(lone && (same_word(word, start, end, "ON") || same_word(word, start, end, "AUTO")))
            on = true;
        else if(lone && same_word(word, start, end, "OFF"))
            off = true;
        else if(lone && same_word(word, start, end, "NOEMS"))
            noems = true;
        else if(lone && same_word(word, start, end, "NOVCPI"))
            novcpi = true;
        else if(same_word(word, start, end, "RAM") && (lone || valued_word))
            ram = true;
        else if(valued_word && same_word(word, start, end, "W"))
        {
            if(same_word(word, end + 1, length, "ON"))
                changes->weitek = true;
            else if(!same_word(word, end + 1, length, "OFF"))
                return bad_word(word, length, bad, size);
        }
        else if(lone && start == 0 && all_digits(word, start, end))
            device = true;  // The memory to give, in KB.
        else if(valued_word && in_list(word, start, end, valued))
            device = true;
        else if(lone && in_list(word, start, end, flags))
            device = true;
        else if(lone && end - start >= 2 && (word[start] == 'M' || word[start] == 'm') &&
                all_digits(word, start + 1, end))
            device = true;  // Mx: a page frame address by number.
        else if(lone && start == 1 && (word[1] == 'P' || word[1] == 'p') && all_hex(word, 2, end))
            device = true;  // /Pmmmm: the page frame.
        else if(valued_word && (word[start] == 'P' || word[start] == 'p') && all_digits(word, start + 1, end))
            device = true;  // Pn=address: one page.
        else
            return bad_word(word, length, bad, size);
    }

    if(off)
    {
        changes->ems = VDMINI_OFF;
        changes->umb = VDMINI_OFF;
    }
    else if(on || noems || novcpi || ram || device)
    {
        changes->ems  = noems ? VDMINI_OFF : VDMINI_ON;
        changes->vcpi = novcpi ? VDMINI_OFF : VDMINI_ON;

        if(noems || ram) changes->umb = VDMINI_ON;
    }

    return VDMINI_RUN;
}

vdmini_result vdmini_dpms(const char *arguments, vdmini_changes *changes, char *bad, size_t size)
{
    const char *word;
    size_t      length, start, end;

    no_changes(changes);
    changes->dpmi_host = VDMINI_ON;

    while(next_word(&arguments, &word, &length))
    {
        if(is_help(word, length)) return VDMINI_HELP;

        name_of(word, length, true, &start, &end);

        if(end != length) return bad_word(word, length, bad, size);

        if(same_word(word, start, end, "ON"))
            changes->dpmi_host = VDMINI_ON;
        else if(same_word(word, start, end, "OFF"))
            changes->dpmi_host = VDMINI_OFF;
        else
            return bad_word(word, length, bad, size);
    }

    return VDMINI_RUN;
}