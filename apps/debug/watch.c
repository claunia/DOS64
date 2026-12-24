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
 * @file watch.c
 * @brief DEBUG's commands for the kernel's watchpoints: .WP and .WPC.
 *
 * A watchpoint is set on an address, a register's value, or a variable by its name, or any lvalue of C or C++, which
 * the evaluator of .P places in memory in the frame chosen: a global's address, or a local's in that frame, which it
 * watches while the frame lasts. @name is a variable, or else a symbol's address, as in DEBUG's other commands.
 *
 * The four watchpoints are the processor's debug registers, which the kernel loads for the debugged program. DEBUG
 * keeps its own copy, so that they hold for every program it loads, and gives them to the kernel when it sets one and
 * each time a program is loaded. Their numbers are C's, decimal or 0x hexadecimal, as in DEBUG's other commands
 * beginning with a dot.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "watch.h"

#define WATCHES 4

#define NAME_SIZE 128

typedef struct
{
    uint64_t address;
    unsigned bytes;
    unsigned kind;             ///< DOS64_WATCH_*, DOS64_WATCH_OFF when unused.
    char     name[NAME_SIZE];  ///< The variable watched, "" for an address.
} watch;

static watch watches[WATCHES];

static const char *skip(const char *p)
{
    while(*p == ' ' || *p == '\t' || *p == ',') p++;

    return p;
}

static const char *kind_name(unsigned kind)
{ return kind == DOS64_WATCH_EXECUTE ? "execution" : kind == DOS64_WATCH_WRITE ? "write" : "read or write"; }

static void list_watches(void)
{
    bool any = false;

    for(unsigned i = 0; i < WATCHES; i++)
        if(watches[i].kind != DOS64_WATCH_OFF)
        {
            printf("%u  %016llX  %u  %s%s%s\n", i, (unsigned long long)watches[i].address, watches[i].bytes,
                   kind_name(watches[i].kind), watches[i].name[0] ? "  " : "", watches[i].name);
            any = true;
        }

    if(!any) printf("No watchpoints\n");
}

/** A register's name at @p p, such as RAX or R8: its value in @p value and the text after it, or NULL. */
static const char *register_value(const char *p, const dos64_debug_registers *registers, uint64_t *value)
{
    static const char *const names[] = {"RAX", "RBX", "RCX", "RDX", "RSI", "RDI", "RBP", "RSP", "R8",
                                        "R9",  "R10", "R11", "R12", "R13", "R14", "R15", "RIP"};

    size_t length = 0;

    while(isalnum((unsigned char)p[length])) length++;

    for(unsigned i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if(strlen(names[i]) == length && !dos64_strnicmp(p, names[i], length))
        {
            *value = (&registers->rax)[i];
            return p + length;
        }

    return NULL;
}

/** A number as C writes it, the whole of the @p length characters at @p p. */
static bool whole_number(const char *p, size_t length, uint64_t *value)
{
    char *end;

    if(!length || !isdigit((unsigned char)*p)) return false;

    *value = strtoull(p, &end, 0);
    return (size_t)(end - p) == length;
}

/**
 * The last word of the @p length characters at @p p, its length in *@p word: where what is before it ends, when it
 * follows an operand, so that it is no part of an expression; 0 when it belongs to the target.
 */
static size_t last_word(const char *p, size_t length, size_t *word)
{
    size_t start = length;

    while(start && p[start - 1] != ' ' && p[start - 1] != '\t' && p[start - 1] != ',') start--;

    *word = length - start;

    size_t before = start;

    while(before && (p[before - 1] == ' ' || p[before - 1] == '\t' || p[before - 1] == ',')) before--;

    // Nothing before it, or an operator: the word belongs to the target.
    if(!before || before == start || !(isalnum((unsigned char)p[before - 1]) || strchr("_)]$", p[before - 1])))
        return 0;

    return before;
}

bool watch_command(const char *args, const dos64_debug_registers *registers, const dbg_expr_env *env,
                   const src_session *session)
{
    const char *p = skip(args);

    if(!*p)
    {
        list_watches();
        return true;
    }

    size_t length = strlen(p);

    while(length && (p[length - 1] == ' ' || p[length - 1] == '\t')) length--;

    // The kind and the size end the line; the target is what is before them.
    unsigned kind = DOS64_WATCH_WRITE, bytes = 0;
    size_t   word, before                    = last_word(p, length, &word);
    uint64_t number;

    if(before && whole_number(p + length - word, word, &number))
    {
        if(!number || number > UINT32_MAX) return false;

        bytes  = (unsigned)number;
        length = before;
        before = last_word(p, length, &word);
    }

    if(before && word == 1 && strchr("WwRrXx", p[length - 1]))
    {
        char letter = (char)toupper((unsigned char)p[length - 1]);

        kind   = letter == 'W' ? DOS64_WATCH_WRITE : letter == 'R' ? DOS64_WATCH_ACCESS : DOS64_WATCH_EXECUTE;
        length = before;
    }

    uint64_t    address, size = 0;
    char        name[NAME_SIZE] = "", error[256];
    const char *after           = register_value(p, registers, &address);

    if(after && (size_t)(after - p) == length)
        ;  // A register's value.
    else if(whole_number(p, length, &address))
        ;  // An address.
    else
    {
        // A variable, or any lvalue: watched whole. @name is a variable, or else a symbol's address, as elsewhere.
        const char *text  = *p == '@' ? p + 1 : p;
        size_t      count = length - (size_t)(text - p);

        if(!count || count >= sizeof(name)) return false;

        memcpy(name, text, count);
        name[count] = '\0';

        if(!dbg_expr_lvalue(env, name, &address, &size, error, sizeof(error)))
        {
            if(*p != '@' || !src_resolve(session, name, count, &address))
            {
                printf("%s\n", error);
                return true;
            }

            size = 0;
        }
    }

    if(!bytes) bytes = kind == DOS64_WATCH_EXECUTE ? 1 : size ? (unsigned)size : 4;

    // The first free one, or the one already on that address.
    unsigned slot = WATCHES;

    for(unsigned i = 0; i < WATCHES && slot == WATCHES; i++)
        if(watches[i].kind != DOS64_WATCH_OFF && watches[i].address == address) slot = i;

    for(unsigned i = 0; i < WATCHES && slot == WATCHES; i++)
        if(watches[i].kind == DOS64_WATCH_OFF) slot = i;

    if(slot == WATCHES)
    {
        printf("All four watchpoints are in use\n");
        return true;
    }

    // The kernel checks the address too, when a program waits.
    bool valid = (bytes == 1 || bytes == 2 || bytes == 4 || bytes == 8) && !(address & (bytes - 1)) &&
                 (kind != DOS64_WATCH_EXECUTE || bytes == 1);

    if(!valid || dos64_debug_watch(slot, address, bytes, kind) == -DOS64_E_INVALID_PARAMETER)
    {
        printf("Cannot watch %u bytes at %016llX: 1, 2, 4 or 8 bytes aligned to their size, 1 for X\n", bytes,
               (unsigned long long)address);
        return true;
    }

    watches[slot] = (watch){.address = address, .bytes = bytes, .kind = kind};
    snprintf(watches[slot].name, sizeof(watches[slot].name), "%s", name);
    printf("Watchpoint %u: %s of %u bytes at %016llX%s%s\n", slot, kind_name(kind), bytes, (unsigned long long)address,
           name[0] ? ", " : "", name);
    return true;
}

bool watch_clear_command(const char *args)
{
    const char *p = skip(args);

    if(*p == '*' && !*skip(p + 1))
    {
        for(unsigned i = 0; i < WATCHES; i++)
        {
            watches[i].kind = DOS64_WATCH_OFF;
            dos64_debug_watch(i, 0, 0, DOS64_WATCH_OFF);
        }

        return true;
    }

    char         *end;
    unsigned long n = strtoul(p, &end, 0);

    if(end == p || *skip(end) || n >= WATCHES) return false;

    watches[n].kind = DOS64_WATCH_OFF;
    dos64_debug_watch((unsigned)n, 0, 0, DOS64_WATCH_OFF);
    return true;
}

void watch_apply(void)
{
    for(unsigned i = 0; i < WATCHES; i++)
        if(watches[i].kind != DOS64_WATCH_OFF)
            dos64_debug_watch(i, watches[i].address, watches[i].bytes, watches[i].kind);
}

bool watch_report(const dos64_debug_event *event)
{
    switch(event->kind)
    {
        case DOS64_DEBUG_EVENT_WATCHPOINT:
        {
            unsigned n = 0;

            while(n < WATCHES && !(event->error_code & 1ULL << n)) n++;

            printf("Watchpoint %u (%s at %016llX)", n, n < WATCHES ? kind_name(watches[n].kind) : "?",
                   (unsigned long long)event->address);

            if(n < WATCHES && watches[n].name[0]) printf(" %s", watches[n].name);

            if(event->error_code & DOS64_DEBUG_WATCH_SYSTEM) printf(", by a system call");

            printf("\n");
            return true;
        }
        default:
            return false;
    }
}