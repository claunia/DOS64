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
 * @file lockdown.c
 * @brief lockdown's messages: requests written as property lists behind their length, and answers gathered and read.
 */

#include "lockdown.h"

#define copy(to, from, n) __builtin_memcpy(to, from, n)

static void set_text(char *to, size_t size, const char *from)
{
    size_t n = 0;

    while(from && from[n] && n + 1 < size)
    {
        to[n] = from[n];
        n++;
    }

    to[n] = 0;
}

static bool same(const char *a, const char *b)
{
    while(*a && *a == *b) a++, b++;

    return *a == *b;
}

void lockdown_init(lockdown *l, const lockdown_host *host, const char *label)
{
    l->host = *host;
    set_text(l->label, sizeof(l->label), label);
    lockdown_reset(l);
}

void lockdown_reset(lockdown *l)
{
    l->pending[0] = 0;
    l->have       = 0;
}

bool lockdown_request(lockdown *l, const char *name, lockdown_fields fields, void *context)
{
    if(l->pending[0]) return false;

    plist_writer w;

    // The length goes in the first 4 bytes, once it is known.
    plist_begin(&w, l->out + 4, sizeof(l->out) - 4);
    plist_dict_begin(&w);

    if(l->label[0])
    {
        plist_key(&w, "Label");
        plist_string(&w, l->label);
    }

    plist_key(&w, "Request");
    plist_string(&w, name);

    if(fields) fields(&w, context);

    plist_dict_end(&w);

    size_t n = plist_end(&w);

    if(!n) return false;

    uint8_t *length = (uint8_t *)l->out;

    length[0] = (uint8_t)(n >> 24);
    length[1] = (uint8_t)(n >> 16);
    length[2] = (uint8_t)(n >> 8);
    length[3] = (uint8_t)n;

    set_text(l->pending, sizeof(l->pending), name);

    if(l->host.send(l->host.context, (const uint8_t *)l->out, (uint32_t)(4 + n))) return true;

    l->pending[0] = 0;
    return false;
}

bool lockdown_query_type(lockdown *l) { return lockdown_request(l, "QueryType", NULL, NULL); }

typedef struct
{
    const char *domain, *key;
} get_value;

static void get_value_fields(plist_writer *w, void *context)
{
    const get_value *g = context;

    if(g->domain)
    {
        plist_key(w, "Domain");
        plist_string(w, g->domain);
    }

    if(g->key)
    {
        plist_key(w, "Key");
        plist_string(w, g->key);
    }
}

bool lockdown_get_value(lockdown *l, const char *domain, const char *key)
{
    get_value g = {domain, key};

    return lockdown_request(l, "GetValue", get_value_fields, &g);
}

/** Reads the answer in in, of @p length bytes after its length, and tells the user. */
static void answer(lockdown *l, uint32_t length)
{
    char request[sizeof(l->pending)];

    set_text(request, sizeof(request), l->pending);
    l->pending[0] = 0;

    plist_arena       arena = {l->arena, sizeof(l->arena), 0};
    const plist_node *reply = plist_parse((const char *)l->in + 4, length, &arena);
    const char       *error = NULL;

    if(!reply || reply->type != PLIST_DICT)
    {
        reply = NULL;
        error = "BadReply";
    }
    else
    {
        const char *name   = plist_get_string(reply, "Request");
        const char *result = plist_get_string(reply, "Result");

        error = plist_get_string(reply, "Error");

        // An answer to another request; Unpair's may name none.
        if(!error && name && !same(name, request))
            error = "BadReply";
        else if(!error && result && same(result, "Failure"))
            error = "Failure";
    }

    if(l->host.answered) l->host.answered(l->host.context, request, reply, error);
}

/** Drops what was gathered, and fails the request waiting: a message the host cannot take. */
static void drop(lockdown *l)
{
    l->have = 0;

    if(!l->pending[0]) return;

    char request[sizeof(l->pending)];

    set_text(request, sizeof(request), l->pending);
    l->pending[0] = 0;

    if(l->host.answered) l->host.answered(l->host.context, request, NULL, "BadReply");
}

void lockdown_input(lockdown *l, const uint8_t *data, uint32_t length)
{
    while(length)
    {
        // The length first, then the message it gives.
        uint32_t want = 4;

        if(l->have >= 4)
            want = 4 + ((uint32_t)l->in[0] << 24 | (uint32_t)l->in[1] << 16 | (uint32_t)l->in[2] << 8 | l->in[3]);

        uint32_t n = want - l->have;

        if(n > length) n = length;

        copy(l->in + l->have, data, n);
        l->have += n;
        data += n;
        length -= n;

        if(l->have < 4) continue;

        uint32_t size = (uint32_t)l->in[0] << 24 | (uint32_t)l->in[1] << 16 | (uint32_t)l->in[2] << 8 | l->in[3];

        // Longer than the host takes, or empty: what follows cannot be trusted to start a message.
        if(size == 0 || size > LOCKDOWN_IN_MAX)
        {
            drop(l);
            return;
        }

        if(l->have == 4 + size)
        {
            l->have = 0;
            answer(l, size);
        }
    }
}