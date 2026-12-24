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
 * @file nfsini.c
 * @brief NFS.INI: an export's settings, from its section, its server's, then [Default] (D397).
 *
 * The file is read three times, from the least particular section that applies to the most, each later one taking the
 * place of what an earlier gave, which is the same as taking each key from the most particular section that has it.
 * A line is checked on the reading of its own section's rank, so each warning is told once.
 */

#include "nfsini.h"

#include <base/format.h>
#include <base/string.h>

#define RANK_NONE    0  ///< A section that does not apply.
#define RANK_DEFAULT 1
#define RANK_SERVER  2
#define RANK_EXPORT  3

void nfsini_defaults(nfsini_settings *settings)
{
    base_memset(settings, 0, sizeof(*settings));
    settings->uid            = NFSINI_DEFAULT_ID;
    settings->gid            = NFSINI_DEFAULT_ID;
    settings->version        = NFSINI_VERSION_AUTO;
    settings->rpcbind_port   = 111;
    settings->hide_dot_files = true;
}

static bool is_blank(char c) { return c == ' ' || c == '\t'; }

/** @p text of @p length bytes, without the blanks at its ends: its new length, its start moved. */
static size_t trim(const char **text, size_t length)
{
    while(length && is_blank(**text))
    {
        (*text)++;
        length--;
    }

    while(length && is_blank((*text)[length - 1])) length--;

    return length;
}

/** Whether @p text of @p length bytes is @p word, without regard to case. */
static bool same_word(const char *text, size_t length, const char *word)
{ return base_strlen(word) == length && !base_strncasecmp(text, word, length); }

/** A decimal number up to @p max: false when it is not one. */
static bool number_of(const char *text, size_t length, uint64_t max, uint64_t *value)
{
    uint64_t n = 0;

    if(!length) return false;

    for(size_t i = 0; i < length; i++)
    {
        if(text[i] < '0' || text[i] > '9') return false;

        n = n * 10 + (uint64_t)(text[i] - '0');

        if(n > max) return false;
    }

    *value = n;
    return true;
}

static bool flag_of(const char *text, size_t length, bool *value)
{
    if(same_word(text, length, "Yes") || same_word(text, length, "On") || same_word(text, length, "1"))
        *value = true;
    else if(same_word(text, length, "No") || same_word(text, length, "Off") || same_word(text, length, "0"))
        *value = false;
    else
        return false;

    return true;
}

static bool groups_of(const char *text, size_t length, nfsini_settings *settings)
{
    uint32_t groups[NFSINI_GROUPS_MAX], count = 0;
    size_t   at = 0;

    while(at < length)
    {
        size_t end = at;

        while(end < length && text[end] != ',') end++;

        const char *item = text + at;
        size_t      size = trim(&item, end - at);
        uint64_t    id;

        if(!number_of(item, size, 0xFFFFFFFFu, &id) || count == NFSINI_GROUPS_MAX) return false;

        groups[count++] = (uint32_t)id;
        at              = end + 1;

        // A comma at the end names no group.
        if(end + 1 == length) return false;
    }

    base_memcpy(settings->groups, groups, sizeof(groups));
    settings->group_count = count;
    return true;
}

static bool string_of(const char *text, size_t length, char *out, size_t size)
{
    if(length >= size) return false;

    base_memcpy(out, text, length);
    out[length] = '\0';
    return true;
}

/** Sets @p key to @p value: false when the key is unknown, with @p known false, or the value bad. */
static bool apply(nfsini_settings *s, const char *key, size_t key_length, const char *value, size_t length, bool *known)
{
    uint64_t n;
    bool     flag;

    *known = true;

    if(same_word(key, key_length, "UID") || same_word(key, key_length, "GID"))
    {
        if(!number_of(value, length, 0xFFFFFFFFu, &n)) return false;

        *(same_word(key, key_length, "UID") ? &s->uid : &s->gid) = (uint32_t)n;
        return true;
    }

    if(same_word(key, key_length, "Groups"))
    {
        if(!length)
        {
            s->group_count = 0;
            return true;
        }

        return groups_of(value, length, s);
    }

    if(same_word(key, key_length, "MachineName")) return string_of(value, length, s->machine, sizeof(s->machine));

    if(same_word(key, key_length, "Version"))
    {
        if(same_word(value, length, "Auto"))
            s->version = NFSINI_VERSION_AUTO;
        else if(same_word(value, length, "3"))
            s->version = NFSINI_VERSION_3;
        else if(same_word(value, length, "4.0"))
            s->version = NFSINI_VERSION_40;
        else if(same_word(value, length, "4.1"))
            s->version = NFSINI_VERSION_41;
        else
            return false;

        return true;
    }

    static const struct
    {
        const char *name;
        size_t      offset;
    } ports[] = {
        {       "Port", offsetof(nfsini_settings,         port)},
        {  "MountPort", offsetof(nfsini_settings,   mount_port)},
        {    "NLMPort", offsetof(nfsini_settings,     nlm_port)},
        {    "NSMPort", offsetof(nfsini_settings,     nsm_port)},
        {"RpcbindPort", offsetof(nfsini_settings, rpcbind_port)},
    };

    for(size_t i = 0; i < sizeof(ports) / sizeof(ports[0]); i++)
        if(same_word(key, key_length, ports[i].name))
        {
            if(!number_of(value, length, 65535, &n) || !n) return false;

            *(uint16_t *)(void *)((char *)s + ports[i].offset) = (uint16_t)n;
            return true;
        }

    if(same_word(key, key_length, "Domain")) return string_of(value, length, s->domain, sizeof(s->domain));

    if(same_word(key, key_length, "User")) return string_of(value, length, s->user, sizeof(s->user));

    if(same_word(key, key_length, "Group")) return string_of(value, length, s->group, sizeof(s->group));

    bool       *flags[] = {&s->hide_dot_files, &s->sync, &s->secure};
    const char *names[] = {"HideDotFiles", "Sync", "Secure"};

    for(size_t i = 0; i < 3; i++)
        if(same_word(key, key_length, names[i]))
        {
            if(!flag_of(value, length, &flag)) return false;

            *flags[i] = flag;
            return true;
        }

    *known = false;
    return false;
}

/** How particular section @p name, of @p length bytes, is for @p export_path of @p server: RANK_*. */
static int rank_of(const char *name, size_t length, const char *server, const char *export_path)
{
    if(same_word(name, length, "Default")) return RANK_DEFAULT;

    // "server:/export": the server is what comes before the last ":/", so that "[fe80::1]:/x" splits right.
    size_t split = length;

    for(size_t i = 0; i + 1 < length; i++)
        if(name[i] == ':' && name[i + 1] == '/') split = i;

    if(split == length) return same_word(name, length, server) ? RANK_SERVER : RANK_NONE;

    if(!same_word(name, split, server)) return RANK_NONE;

    size_t rest = length - split - 1;

    return base_strlen(export_path) == rest && !base_strncmp(name + split + 1, export_path, rest) ? RANK_EXPORT
                                                                                                  : RANK_NONE;
}

static void warn(nfsini_warning warning, void *context, unsigned line, const char *format, const char *text,
                 size_t length)
{
    char why[160], item[64];

    if(!warning) return;

    if(length >= sizeof(item)) length = sizeof(item) - 1;

    base_memcpy(item, text, length);
    item[length] = '\0';
    base_snprintf(why, sizeof(why), format, item);
    warning(context, line, why);
}

void nfsini_read(nfsini_settings *settings, const char *text, size_t length, const char *server,
                 const char *export_path, nfsini_warning warning, void *context)
{
    for(int pass = RANK_DEFAULT; pass <= RANK_EXPORT; pass++)
    {
        int      rank = RANK_NONE;
        unsigned line = 0;

        for(size_t at = 0; at < length;)
        {
            size_t end = at;

            while(end < length && text[end] != '\n' && text[end] != '\r') end++;

            const char *item = text + at;
            size_t      size = end - at;
            size_t      next = end;

            if(next < length && text[next] == '\r') next++;

            if(next < length && text[next] == '\n') next++;

            // A line with neither ends where the text does.
            if(next == end) next = length;

            line++;
            at = next;

            // A comment runs from ";" to the line's end.
            for(size_t i = 0; i < size; i++)
                if(item[i] == ';')
                {
                    size = i;
                    break;
                }

            size = trim(&item, size);

            if(!size) continue;

            if(item[0] == '[')
            {
                size_t close = size;

                while(close > 1 && item[close - 1] != ']') close--;

                if(close <= 1)
                {
                    rank = RANK_NONE;

                    if(pass == RANK_DEFAULT) warn(warning, context, line, "a section without its ]: %s", item, size);

                    continue;
                }

                const char *name        = item + 1;
                size_t      name_length = trim(&name, close - 2);

                rank = rank_of(name, name_length, server, export_path);
                continue;
            }

            if(rank != pass) continue;

            const char *equals = base_memchr(item, '=', size);

            if(!equals)
            {
                warn(warning, context, line, "not Key=Value: %s", item, size);
                continue;
            }

            const char *key        = item;
            size_t      key_length = trim(&key, (size_t)(equals - item));
            const char *value      = equals + 1;
            size_t      value_size = trim(&value, size - (size_t)(equals + 1 - item));
            bool        known;

            if(!apply(settings, key, key_length, value, value_size, &known))
                warn(warning, context, line, known ? "a bad value of %s" : "an unknown key, %s", key, key_length);
        }
    }
}