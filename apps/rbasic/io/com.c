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
 * @file com.c
 * @brief The options of OPEN "COMn:speed,parity,data,stop,options", checked as QBasic 1.1 checks them.
 *
 * Each case was opened on QBasic: the speeds it takes are 75 to 19200 of the usual ones, the parities N, E, O, S and
 * M, 5 to 8 data bits (8 only without parity), 1 or 2 stop bits, and the options RS, CS, DS, CD, OP, RB, TB (each with
 * a number up to 65535 or none), LF, ASC and BIN, but not ASC with BIN. Blanks around each field are allowed, and a
 * wrong one is Bad file name.
 */

#include "io/internal.h"

#include <ctype.h>
#include <string.h>

/** One field between commas, its blanks around taken off. */
typedef struct
{
    const uint8_t *s;
    size_t         len;
} field;

static field next_field(const uint8_t **p, const uint8_t *end, bool *more)
{
    const uint8_t *s = *p;
    const uint8_t *c = s;
    while(c < end && *c != ',') c++;
    *more = c < end;
    *p    = c < end ? c + 1 : c;
    while(s < c && *s == ' ') s++;
    while(c > s && c[-1] == ' ') c--;
    field f = {s, (size_t)(c - s)};
    return f;
}

/** A field that is a number of up to five digits, blanks between them not counted. */
static bool number(field f, uint32_t *out)
{
    if(f.len == 0) return false;
    uint32_t v = 0;
    for(size_t i = 0; i < f.len; i++)
    {
        if(f.s[i] == ' ') continue;
        if(!isdigit(f.s[i]) || v > 6553) return false;
        v = v * 10 + (uint32_t)(f.s[i] - '0');
    }
    if(v > 65535) return false;
    *out = v;
    return true;
}

static bool keyword(field f, const char *word, field *rest)
{
    size_t n = strlen(word);
    if(f.len < n) return false;
    for(size_t i = 0; i < n; i++)
        if(toupper(f.s[i]) != word[i]) return false;
    rest->s   = f.s + n;
    rest->len = f.len - n;
    while(rest->len && *rest->s == ' ') rest->s++, rest->len--;
    return true;
}

int rbio_com_parse(const uint8_t *options, size_t len, rbio_com_options *out)
{
    static const uint32_t speeds[] = {75, 110, 150, 300, 600, 1200, 1800, 2400, 4800, 9600, 19200};
    memset(out, 0, sizeof(*out));
    out->speed       = 300;
    out->parity      = 'E';
    out->data        = 7;
    out->cs          = 1000;
    out->ds          = 1000;
    out->rb          = 512;
    out->tb          = 512;
    const uint8_t *p = options, *end = options + len;
    bool           more     = len > 0;
    bool           cs_given = false;
    for(int i = 0; i < 4 && more; i++)
    {
        field f = next_field(&p, end, &more);
        if(f.len == 0) continue;
        uint32_t v;
        switch(i)
        {
            case 0:
            {
                if(!number(f, &v)) return RB_ERR_BAD_FILE_NAME;
                size_t k = 0;
                while(k < sizeof(speeds) / sizeof(speeds[0]) && speeds[k] != v) k++;
                if(k == sizeof(speeds) / sizeof(speeds[0])) return RB_ERR_BAD_FILE_NAME;
                out->speed = v;
                break;
            }
            case 1:
                if(f.len != 1 || strchr("NEOSM", toupper(f.s[0])) == NULL) return RB_ERR_BAD_FILE_NAME;
                out->parity = (char)toupper(f.s[0]);
                break;
            case 2:
                if(!number(f, &v) || v < 5 || v > 8) return RB_ERR_BAD_FILE_NAME;
                out->data = (uint8_t)v;
                break;
            case 3:
                if(!number(f, &v) || v < 1 || v > 2) return RB_ERR_BAD_FILE_NAME;
                out->stop = (uint8_t)v;
                break;
        }
    }
    if(out->data == 8 && out->parity != 'N') return RB_ERR_BAD_FILE_NAME;
    if(out->stop == 0) out->stop = out->speed <= 110 ? 2 : 1;
    while(more)
    {
        field f = next_field(&p, end, &more), rest;
        if(f.len == 0) continue;
        uint32_t *value = NULL;
        if(keyword(f, "RS", &rest) && rest.len == 0)
            out->rs = true;
        else if(keyword(f, "LF", &rest) && rest.len == 0)
            out->lf = true;
        else if(keyword(f, "ASC", &rest) && rest.len == 0)
            out->asc = true;
        else if(keyword(f, "BIN", &rest) && rest.len == 0)
            out->bin = true;
        else if(keyword(f, "CS", &rest))
            value = &out->cs, cs_given = true;
        else if(keyword(f, "DS", &rest))
            value = &out->ds;
        else if(keyword(f, "CD", &rest))
            value = &out->cd;
        else if(keyword(f, "OP", &rest))
            value = &out->op;
        else if(keyword(f, "RB", &rest))
            value = &out->rb;
        else if(keyword(f, "TB", &rest))
            value = &out->tb;
        else
            return RB_ERR_BAD_FILE_NAME;
        if(value != NULL && rest.len && !number(rest, value)) return RB_ERR_BAD_FILE_NAME;
    }
    if(out->asc && out->bin) return RB_ERR_BAD_FILE_NAME;
    if(out->rs && !cs_given) out->cs = 0;
    if(!out->asc) out->bin = true;
    return RB_OK;
}