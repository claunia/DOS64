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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file groups.c
 * @brief The merger of a package's group shortcuts into MAXVIEW.INI's text (D470).
 *
 * MAXVIEW.INI holds the program groups as [GroupN] sections, each with its Name and its ShortcutK lines,
 * a shortcut's value being its label, '|' and its command. The merger works line by line and keeps
 * everything it does not touch byte for byte, so a hand-edited file survives a package's install.
 *
 * This file is pure logic: no file calls, so the host's unit tests exercise it directly.
 */

#include <pkg/groups.h>

#include <stdio.h>
#include <string.h>

/* MAXVIEW's own limit of shortcuts in a group (apps/maxview/groups.h), which the sections scanned here
 * stay within. */
#define PT_GROUP_SHORTCUTS 64

static bool is_space(char c) { return c == ' ' || c == '\t'; }

static char upper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

/** Whether the @p an bytes at @p a are the text @p b, letter case aside. */
static bool same_n(const char *a, size_t an, const char *b)
{
    if(an != strlen(b)) return false;

    for(size_t i = 0; i < an; i++)
        if(upper(a[i]) != upper(b[i])) return false;

    return true;
}

/** Whether the @p an bytes at @p a begin with the text @p b, letter case aside. */
static bool begins_n(const char *a, size_t an, const char *b)
{
    size_t bn = strlen(b);

    if(an < bn) return false;

    for(size_t i = 0; i < bn; i++)
        if(upper(a[i]) != upper(b[i])) return false;

    return true;
}

/** The line at @p at: its content's length without the line ending in @p content, with it in @p full;
 *  returns the offset of the next line. */
static size_t line_at(const char *buf, size_t len, size_t at, size_t *content, size_t *full)
{
    size_t end = at;

    while(end < len && buf[end] != '\r' && buf[end] != '\n') end++;

    *content = end - at;

    if(end < len && buf[end] == '\r') end++;

    if(end < len && buf[end] == '\n') end++;

    *full = end - at;
    return end;
}

/** The start of the line whose ending finishes at @p end. */
static size_t line_before(const char *buf, size_t end)
{
    size_t at = end;

    if(at > 0 && buf[at - 1] == '\n') at--;

    if(at > 0 && buf[at - 1] == '\r') at--;

    while(at > 0 && buf[at - 1] != '\n') at--;

    return at;
}

/** A section header's name: when the line at @p at starts with '[', the name between the brackets is set
 *  in @p name and its length returned; 0 when the line is not a header. */
static size_t section_name(const char *buf, size_t len, size_t at, const char **name)
{
    size_t content, full;

    line_at(buf, len, at, &content, &full);

    if(content < 2 || buf[at] != '[') return 0;

    const char *close = memchr(buf + at + 1, ']', content - 1);

    if(!close) return 0;

    *name = buf + at + 1;
    return (size_t)(close - *name);
}

/** The number of a [GroupN] header, or 0 when the line at @p at is not one. */
static int group_number(const char *buf, size_t len, size_t at)
{
    const char *name;
    size_t      n = section_name(buf, len, at, &name);

    if(n < 6 || !begins_n(name, n, "Group")) return 0;

    int number = 0;

    for(size_t i = 5; i < n; i++)
    {
        if(name[i] < '0' || name[i] > '9') return 0;

        number = number * 10 + (name[i] - '0');
    }

    return number;
}

/** A body line's key and value: the key's length without its trailing blanks in @p key_length, the value
 *  without the blanks around it at @p value; false when the line has no '='. */
static bool key_value(const char *buf, size_t at, size_t content, size_t *key_length, const char **value,
                      size_t *value_length)
{
    const char *equals = memchr(buf + at, '=', content);

    if(!equals) return false;

    size_t kl = (size_t)(equals - (buf + at));

    while(kl && is_space(buf[at + kl - 1])) kl--;

    const char *v  = equals + 1;
    size_t      vl = content - (size_t)(v - (buf + at));

    while(vl && is_space(*v)) v++, vl--;

    while(vl && is_space(v[vl - 1])) vl--;

    *key_length   = kl;
    *value        = v;
    *value_length = vl;
    return true;
}

/** One group section, found by the scan: its header's offset, its body's end (the next header or the
 *  text's end), its number, its name and its shortcut lines' offsets and key numbers. The commands are
 *  read from the text when compared, not copied. */
typedef struct
{
    size_t header, end;
    int    number;
    char   name[64];
    size_t sc_at[PT_GROUP_SHORTCUTS];
    int    sc_k[PT_GROUP_SHORTCUTS];
    int    sc_count;
} group_section;

/** The command of the shortcut line at @p g's @p i-th shortcut: the value after its '|', or the whole
 *  value when there is none; its length in @p n. */
static const char *sc_command(const char *buf, size_t len, const group_section *g, int i, size_t *n)
{
    size_t content, full;

    line_at(buf, len, g->sc_at[i], &content, &full);

    size_t      kl;
    const char *value;
    size_t      vl;

    if(!key_value(buf, g->sc_at[i], content, &kl, &value, &vl)) return "";

    const char *bar = memchr(value, '|', vl);

    if(!bar)
    {
        *n = vl;
        return value;
    }

    *n = vl - (size_t)(bar + 1 - value);
    return bar + 1;
}

/** Scans the text, filling @p g with the group section whose Name is @p wanted (letter case aside) and
 *  @p max_number with the highest [GroupN] number seen. Returns false when no group has that name. */
static bool find_group(const char *buf, size_t len, const char *wanted, group_section *g, int *max_number)
{
    memset(g, 0, sizeof(*g));
    *max_number = 0;

    bool   found = false;
    size_t at    = 0;

    while(at < len)
    {
        size_t content, full;
        size_t next = line_at(buf, len, at, &content, &full);
        int    number = group_number(buf, len, at);

        if(!number)
        {
            at = next;
            continue;
        }

        if(number > *max_number) *max_number = number;

        /* The section's body runs to the next header. */
        size_t end = next;
        const char *unused;

        while(end < len && !section_name(buf, len, end, &unused))
        {
            line_at(buf, len, end, &content, &full);
            end += full;
        }

        if(!found)
        {
            group_section cur;
            memset(&cur, 0, sizeof(cur));
            cur.header = at;
            cur.end    = end;
            cur.number = number;

            size_t body = next;

            while(body < end)
            {
                size_t cl, fl;
                size_t bnext = line_at(buf, len, body, &cl, &fl);
                size_t kl;
                const char *value;
                size_t      vl;

                if(key_value(buf, body, cl, &kl, &value, &vl))
                {
                    if(kl == 4 && begins_n(buf + body, kl, "Name"))
                    {
                        size_t n = vl < sizeof(cur.name) - 1 ? vl : sizeof(cur.name) - 1;
                        memcpy(cur.name, value, n);
                        cur.name[n] = '\0';
                    }
                    else if(kl > 8 && begins_n(buf + body, kl, "Shortcut") && cur.sc_count < PT_GROUP_SHORTCUTS)
                    {
                        int k = 0;

                        for(size_t i = 8; i < kl; i++)
                        {
                            char c = buf[body + i];
                            if(c < '0' || c > '9')
                            {
                                k = -1;
                                break;
                            }
                            k = k * 10 + (c - '0');
                        }

                        if(k > 0)
                        {
                            cur.sc_at[cur.sc_count] = body;
                            cur.sc_k[cur.sc_count]  = k;
                            cur.sc_count++;
                        }
                    }
                }

                body = bnext;
            }

            if(same_n(cur.name, strlen(cur.name), wanted))
            {
                *g    = cur;
                found = true;
            }
        }

        at = end;
    }

    return found;
}

/** The line ending the text uses: CRLF when any line has it or the text is empty (MAXVIEW writes CRLF),
 *  LF otherwise. */
static const char *eol_of(const char *buf, size_t len)
{
    if(len == 0) return "\r\n";

    for(size_t i = 0; i + 1 < len; i++)
        if(buf[i] == '\r' && buf[i + 1] == '\n') return "\r\n";

    return "\n";
}

/** Inserts @p add bytes of @p what at @p at, moving the tail; false when they do not fit. */
static bool insert(char *buf, size_t *len, size_t size, size_t at, const char *what, size_t add)
{
    if(*len + add > size) return false;

    memmove(buf + at + add, buf + at, *len - at);
    memcpy(buf + at, what, add);
    *len += add;
    return true;
}

/** Deletes @p count bytes at @p at. */
static void delete_at(char *buf, size_t *len, size_t at, size_t count)
{
    memmove(buf + at, buf + at + count, *len - at - count);
    *len -= count;
}

/** Applies one shortcut to the text in place, its length in @p len. With @p remove, takes it out by its
 *  command and drops a group left without shortcuts; otherwise appends it to its group, creating the
 *  group when absent. False only when an insertion does not fit in @p size. */
static bool apply_one(char *buf, size_t *len, size_t size, const pkg_group_shortcut *s, bool remove)
{
    group_section g;
    int           max_number;
    bool          found = find_group(buf, *len, s->group, &g, &max_number);

    if(remove)
    {
        if(!found) return true;

        for(int i = 0; i < g.sc_count; i++)
        {
            size_t      n;
            const char *cmd = sc_command(buf, *len, &g, i, &n);

            if(!same_n(cmd, n, s->command)) continue;

            if(g.sc_count == 1)
            {
                /* The group's only shortcut: the whole section goes, with the blank line before it; the
                 * blank line before the next section stays as the separator, when one was removed. */
                size_t from = g.header;
                size_t prev = line_before(buf, from);
                size_t cl, fl;

                line_at(buf, *len, prev, &cl, &fl);

                bool blank_before = cl == 0 && prev + fl == from;

                if(blank_before) from = prev;

                size_t to = g.end;

                if(blank_before && to < *len)
                {
                    size_t before = line_before(buf, to);

                    line_at(buf, *len, before, &cl, &fl);

                    if(cl == 0 && before + fl == to) to = before;
                }

                delete_at(buf, len, from, to - from);
            }
            else
            {
                size_t content, full;
                line_at(buf, *len, g.sc_at[i], &content, &full);
                delete_at(buf, len, g.sc_at[i], full);
            }

            return true;
        }

        return true;
    }

    const char *eol = eol_of(buf, *len);

    if(found)
    {
        for(int i = 0; i < g.sc_count; i++)
        {
            size_t  n;
            const char *cmd = sc_command(buf, *len, &g, i, &n);

            if(same_n(cmd, n, s->command)) return true; /* already there */
        }

        int k = 1;

        for(int i = 0; i < g.sc_count; i++)
            if(g.sc_k[i] >= k) k = g.sc_k[i] + 1;

        char line[PKG_PATH_MAX + 160];
        int  n = snprintf(line, sizeof(line), "Shortcut%d=%s|%s%s", k, s->label, s->command, eol);

        if(n < 0 || (size_t)n >= sizeof(line)) return false;

        /* The section's end: before the blank line that separates the next section, when there is one,
         * and after the last line's ending when the file ends without one. */
        size_t at = g.end;

        if(at < *len)
        {
            size_t prev = line_before(buf, at);
            size_t cl, fl;

            line_at(buf, *len, prev, &cl, &fl);

            if(cl == 0 && prev + fl == at) at = prev;
        }

        if(at > 0 && buf[at - 1] != '\n')
        {
            if(!insert(buf, len, size, at, eol, strlen(eol))) return false;

            at += strlen(eol);
        }

        return insert(buf, len, size, at, line, (size_t)n);
    }

    /* No group has that name: a new section at the end, after a blank separator line. */
    char block[PKG_PATH_MAX + 256];
    int  n = snprintf(block, sizeof(block), "[Group%d]%sName=%s%sShortcut1=%s|%s%s", max_number + 1, eol,
                      s->group, eol, s->label, s->command, eol);

    if(n < 0 || (size_t)n >= sizeof(block)) return false;

    if(*len > 0)
    {
        if(buf[*len - 1] != '\n' && !insert(buf, len, size, *len, eol, strlen(eol))) return false;

        if(!insert(buf, len, size, *len, eol, strlen(eol))) return false; /* the blank separator line */
    }

    return insert(buf, len, size, *len, block, (size_t)n);
}

bool pkg_groups_merge(const char *text, size_t length, const pkg_manifest *manifest, bool remove,
                      char *out, size_t size, size_t *out_length)
{
    if(length > size) return false;

    memmove(out, text, length);

    size_t len = length;

    for(uint32_t i = 0; i < manifest->shortcut_count; i++)
        if(!apply_one(out, &len, size, &manifest->shortcuts[i], remove)) return false;

    *out_length = len;
    return true;
}