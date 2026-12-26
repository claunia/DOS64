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
 * @file clipboard.c
 * @brief The host's clipboard: the same information in several named formats at once (D402).
 *
 * The store is the host's own, one for every program SAPPHIRE runs, so a copy in one program pastes
 * in another and survives the copying program ending. The pure functions take the store as a
 * parameter, so the host unit tests exercise them; the host_clipboard_* wrappers hold the one store.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "clipboard.h"

/* ----- The store. */

void clipboard_clear(clipboard *c)
{
    if(!c) return;

    for(int i = 0; i < c->count; i++) free(c->formats[i].data);

    memset(c, 0, sizeof(*c));
}

/* A format name: 1 to CLIPBOARD_NAME_MAX-1 printable ASCII characters, no spaces at the ends. */
static bool name_ok(const char *name)
{
    if(!name || !*name) return false;

    size_t len = strlen(name);

    if(len >= CLIPBOARD_NAME_MAX) return false;
    if(name[0] == ' ' || name[len - 1] == ' ') return false;

    for(size_t i = 0; i < len; i++)
        if(name[i] < 32 || name[i] > 126) return false;

    return true;
}

/* Names match without case, as MIME types do. */
static bool name_equal(const char *a, const char *b)
{
    while(*a && *b)
    {
        char ca = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
        char cb = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;

        if(ca != cb) return false;

        a++;
        b++;
    }

    return *a == *b;
}

bool clipboard_offer(clipboard *c, const char *name, const void *data, size_t size)
{
    /* A zero-size format would make clipboard_get's 0 ambiguous with "not offered". */
    if(!c || !name_ok(name) || size == 0 || size > CLIPBOARD_MAX_SIZE || !data) return false;

    int at = -1;

    for(int i = 0; i < c->count; i++)
        if(name_equal(c->formats[i].name, name)) { at = i; break; }

    if(at < 0)
    {
        if(c->count >= CLIPBOARD_MAX_FORMATS) return false;
        at = c->count;
    }

    uint8_t *copy = malloc(size);

    if(!copy) return false;

    memcpy(copy, data, size);

    if(at < c->count) free(c->formats[at].data);
    else c->count++;

    memset(&c->formats[at], 0, sizeof(c->formats[at]));
    snprintf(c->formats[at].name, sizeof(c->formats[at].name), "%s", name);
    c->formats[at].data = copy;
    c->formats[at].size = size;

    return true;
}

int clipboard_count(const clipboard *c)
{
    return c ? c->count : 0;
}

const char *clipboard_name(const clipboard *c, int index)
{
    if(!c || index < 0 || index >= c->count) return NULL;

    return c->formats[index].name;
}

size_t clipboard_get(const clipboard *c, const char *name, void *buffer, size_t size)
{
    if(!c || !name) return 0;

    for(int i = 0; i < c->count; i++)
        if(name_equal(c->formats[i].name, name))
        {
            if(buffer && size > 0)
            {
                size_t n = c->formats[i].size < size ? c->formats[i].size : size;
                memcpy(buffer, c->formats[i].data, n);
            }

            return c->formats[i].size;
        }

    return 0;
}

/* ----- The host's one store. */

static clipboard the_clipboard;

void host_clipboard_clear(void)
{
    clipboard_clear(&the_clipboard);
}

bool host_clipboard_offer(const char *name, const void *data, int size)
{
    if(size < 0) return false;

    return clipboard_offer(&the_clipboard, name, data, (size_t)size);
}

int host_clipboard_count(void)
{
    return clipboard_count(&the_clipboard);
}

const char *host_clipboard_name(int index)
{
    return clipboard_name(&the_clipboard, index);
}

int host_clipboard_get(const char *name, void *buffer, int size)
{
    if(size < 0) return 0;

    return (int)clipboard_get(&the_clipboard, name, buffer, (size_t)size);
}
