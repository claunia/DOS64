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
 * @file inspect.c
 * @brief DEBUG's commands for frames and expressions: .K, .F, .V, .P, .W, .WL and .WC.
 */

#include "inspect.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

void insp_init(dbg_inspect *inspect, const src_session *session, void *user,
               bool (*read_memory)(void *user, uint64_t address, void *buffer, size_t size),
               bool (*write_memory)(void *user, uint64_t address, const void *buffer, size_t size),
               bool (*write_register)(void *user, unsigned reg, uint64_t value))
{
    memset(inspect, 0, sizeof(*inspect));
    stk_init(&inspect->stack, session, user, read_memory, write_memory, write_register);
}

void insp_images_changed(dbg_inspect *inspect) { stk_forget(&inspect->stack); }

/** Shows .W's expression @p n with its value in the frame chosen. */
static void show_watch(dbg_inspect *inspect, size_t n, FILE *out)
{
    dbg_expr_env env;

    stk_chosen_env(&inspect->stack, &env);
    fprintf(out, "%u: %s = ", (unsigned)n, inspect->watches[n]);
    dbg_expr_print(&env, inspect->watches[n], out);
}

static void show_watches(dbg_inspect *inspect, FILE *out, bool say_none)
{
    bool any = false;

    for(size_t n = 0; n < INSP_MAX_WATCHES; n++)
        if(inspect->watches[n][0])
        {
            show_watch(inspect, n, out);
            any = true;
        }

    if(!any && say_none) fprintf(out, "No expressions are watched\n");
}

void insp_stopped(dbg_inspect *inspect, const cfi_regs *registers, FILE *out)
{
    stk_stopped(&inspect->stack, registers);
    show_watches(inspect, out, false);
}

void insp_ended(dbg_inspect *inspect) { stk_ended(&inspect->stack); }

bool insp_truth(dbg_inspect *inspect, const char *text, bool *truth, char *error, size_t error_size)
{
    dbg_expr_env env;

    stk_env(&inspect->stack, 0, &env);
    return dbg_expr_truth(&env, text, truth, error, error_size);
}

static const char *skip(const char *p)
{
    while(*p == ' ' || *p == '\t') p++;

    return p;
}

/** The text of an expression: the rest of the line, without its trailing blanks. */
static size_t expression_length(const char *p)
{
    size_t n = strlen(p);

    while(n && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;

    return n;
}

static bool command_print(dbg_inspect *inspect, const char *args, FILE *out)
{
    size_t length = expression_length(args);

    if(!length) return false;

    char *text = malloc(length + 1);

    if(!text) return false;

    memcpy(text, args, length);
    text[length] = 0;

    dbg_expr_env env;

    stk_chosen_env(&inspect->stack, &env);
    dbg_expr_print(&env, text, out);
    free(text);
    return true;
}

static bool command_watch(dbg_inspect *inspect, const char *args, FILE *out)
{
    size_t length = expression_length(args);

    if(!length) return false;

    if(length >= INSP_WATCH_SIZE)
    {
        fprintf(out, "The expression is too long\n");
        return true;
    }

    for(size_t n = 0; n < INSP_MAX_WATCHES; n++)
        if(!inspect->watches[n][0])
        {
            memcpy(inspect->watches[n], args, length);
            inspect->watches[n][length] = 0;

            if(inspect->stack.stopped) show_watch(inspect, n, out);

            return true;
        }

    fprintf(out, "Too many expressions are watched\n");
    return true;
}

static bool command_watch_clear(dbg_inspect *inspect, const char *args, FILE *out)
{
    size_t length = expression_length(args);

    if(length == 1 && *args == '*')
    {
        memset(inspect->watches, 0, sizeof(inspect->watches));
        return true;
    }

    char         *end;
    unsigned long n = strtoul(args, &end, 0);

    if(!length || !isdigit((unsigned char)*args) || *skip(end)) return false;

    if(n >= INSP_MAX_WATCHES || !inspect->watches[n][0])
    {
        fprintf(out, "No expression %lu is watched\n", n);
        return true;
    }

    inspect->watches[n][0] = 0;
    return true;
}

bool insp_command(dbg_inspect *inspect, const char *line, FILE *out)
{
    const char *p = skip(line);

    if(*p != '.') return false;

    p++;

    size_t word = 0;

    while(isalpha((unsigned char)p[word])) word++;

    char name[4] = "";

    if(word > 2) return false;

    for(size_t i = 0; i < word; i++) name[i] = (char)toupper((unsigned char)p[i]);

    const char *args = skip(p + word);

    if(!strcmp(name, "P")) return command_print(inspect, args, out);
    if(!strcmp(name, "W")) return command_watch(inspect, args, out);
    if(!strcmp(name, "WC")) return command_watch_clear(inspect, args, out);

    if(!strcmp(name, "WL"))
    {
        if(*args) return false;

        show_watches(inspect, out, true);
        return true;
    }

    if(!strcmp(name, "K"))
    {
        if(*args) return false;

        stk_backtrace(&inspect->stack, out);
        return true;
    }

    if(!strcmp(name, "F")) return stk_choose(&inspect->stack, args, out);

    if(!strcmp(name, "V"))
    {
        if(*args) return false;

        stk_locals(&inspect->stack, out);
        return true;
    }

    return false;
}