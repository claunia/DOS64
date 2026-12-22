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
 * @file env.c
 * @brief The program's environment (ENVIRON, ENVIRON$), which SHELL's commands inherit, and its command line
 *        (COMMAND$).
 *
 * Measured on QBasic 1.1: a setting is a name, then an equals sign or blanks, then the value; a name is matched with
 * its case; a variable set again moves to the end; an empty value removes it.
 */

#include "io/internal.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/** The length of an environment string's name, up to its equals sign. */
static size_t name_len(const rbio_env *e)
{
    const char *eq = memchr(e->text, '=', e->len);
    return eq ? (size_t)(eq - e->text) : e->len;
}

static ptrdiff_t find(const rbio *io, const uint8_t *name, size_t len)
{
    for(size_t i = 0; i < io->nenv; i++)
        if(name_len(&io->env[i]) == len && memcmp(io->env[i].text, name, len) == 0) return (ptrdiff_t)i;
    return -1;
}

static void remove_at(rbio *io, size_t i)
{
    free(io->env[i].text);
    memmove(&io->env[i], &io->env[i + 1], (io->nenv - i - 1) * sizeof(*io->env));
    io->nenv--;
}

/** Adds NAME=value at the end. */
static int append(rbio *io, const uint8_t *name, size_t nlen, const uint8_t *value, size_t vlen)
{
    if(io->nenv == io->env_size)
    {
        size_t    size = io->env_size ? io->env_size * 2 : 16;
        rbio_env *e    = realloc(io->env, size * sizeof(*e));
        if(e == NULL) return RB_ERR_OUT_OF_MEMORY;
        io->env      = e;
        io->env_size = size;
    }
    char *text = malloc(nlen + vlen + 2);
    if(text == NULL) return RB_ERR_OUT_OF_MEMORY;
    memcpy(text, name, nlen);
    text[nlen] = '=';
    memcpy(text + nlen + 1, value, vlen);
    text[nlen + vlen + 1]   = 0;
    io->env[io->nenv].text  = text;
    io->env[io->nenv++].len = nlen + vlen + 1;
    return RB_OK;
}

int rbio_env_init(rbio *io, const char *const *env)
{
    while(io->nenv) remove_at(io, io->nenv - 1);
    for(; env != NULL && *env != NULL; env++)
    {
        const char *eq = strchr(*env, '=');
        if(eq == NULL) continue;
        int err = append(io, (const uint8_t *)*env, (size_t)(eq - *env), (const uint8_t *)eq + 1, strlen(eq + 1));
        if(err) return err;
    }
    return RB_OK;
}

int rbio_environ(rbio *io, const rbrt_str *setting)
{
    const uint8_t *s   = setting->data;
    size_t         len = setting->len;
    size_t         n   = 0;
    while(n < len && s[n] != '=' && s[n] != ' ') n++;
    if(n == 0 || n == len) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    size_t v = n;
    while(v < len && s[v] == ' ') v++;
    if(v < len && s[v] == '=' && (s[n] == ' ' || v == n)) v++;
    ptrdiff_t at = find(io, s, n);
    if(at >= 0) remove_at(io, (size_t)at);
    if(v == len) return RB_OK;
    return append(io, s, n, s + v, len - v);
}

int rbio_environ_name(rbio *io, const rbrt_str *name, rbrt_str *out)
{
    if(name->len == 0) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    ptrdiff_t at = find(io, name->data, name->len);
    if(at < 0) return rbrt_str_set(io->heap, out, NULL, 0);
    size_t n = name_len(&io->env[at]) + 1;
    return rbrt_str_set(io->heap, out, io->env[at].text + n, io->env[at].len - n);
}

int rbio_environ_index(rbio *io, int n, rbrt_str *out)
{
    if(n < 1 || n > 255) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if((size_t)n > io->nenv) return rbrt_str_set(io->heap, out, NULL, 0);
    return rbrt_str_set(io->heap, out, io->env[n - 1].text, io->env[n - 1].len);
}

int rbio_set_command(rbio *io, const char *line)
{
    while(*line == ' ' || *line == '\t') line++;
    size_t len = strlen(line);
    char  *c   = malloc(len + 1);
    if(c == NULL) return RB_ERR_OUT_OF_MEMORY;
    for(size_t i = 0; i <= len; i++) c[i] = (char)toupper((unsigned char)line[i]);
    free(io->command);
    io->command = c;
    return RB_OK;
}

int rbio_command(rbio *io, rbrt_str *out)
{
    const char *c = io->command ? io->command : "";
    return rbrt_str_set(io->heap, out, c, strlen(c));
}