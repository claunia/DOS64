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
 * @brief DEBUG's commands for the kernel's watchpoints and the debugged program's modules: .WP, .WPC and .DLL.
 *
 * The four watchpoints are the processor's debug registers, which the kernel loads for the debugged program. DEBUG
 * keeps its own copy, so that they hold for every program it loads, and gives them to the kernel when it sets one and
 * each time a program is loaded. Their numbers are C's, decimal or 0x hexadecimal, as in DEBUG's other commands
 * beginning with a dot. The modules, the program and the DLLs it was linked with, are listed from the kernel.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "watch.h"

#define WATCHES 4

typedef struct
{
    uint64_t address;
    unsigned bytes;
    unsigned kind;  ///< DOS64_WATCH_*, DOS64_WATCH_OFF when unused.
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
            printf("%u  %016llX  %u  %s\n", i, (unsigned long long)watches[i].address, watches[i].bytes,
                   kind_name(watches[i].kind));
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

bool watch_command(const char *args, const dos64_debug_registers *registers)
{
    const char *p = skip(args);

    if(!*p)
    {
        list_watches();
        return true;
    }

    uint64_t    address;
    const char *after = register_value(p, registers, &address);
    char       *end;

    if(!after)
    {
        address = strtoull(p, &end, 0);

        if(end == p) return false;

        after = end;
    }

    p = skip(after);

    unsigned kind = DOS64_WATCH_WRITE, bytes = 0;

    if(*p && strchr("WwRrXx", *p) && (!p[1] || p[1] == ' ' || p[1] == '\t'))
    {
        char letter = (char)toupper((unsigned char)*p);

        kind = letter == 'W' ? DOS64_WATCH_WRITE : letter == 'R' ? DOS64_WATCH_ACCESS : DOS64_WATCH_EXECUTE;
        p    = skip(p + 1);
    }

    if(*p)
    {
        bytes = (unsigned)strtoul(p, &end, 0);

        if(end == p || *skip(end)) return false;
    }

    if(!bytes) bytes = kind == DOS64_WATCH_EXECUTE ? 1 : 4;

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
    printf("Watchpoint %u: %s of %u bytes at %016llX\n", slot, kind_name(kind), bytes, (unsigned long long)address);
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

bool modules_command(const char *args)
{
    if(*skip(args)) return false;

    dos64_module_info info;

    if(dos64_debug_module(0, &info) < 0)
    {
        printf("No program loaded\n");
        return true;
    }

    printf("Base              Size      Name         Path\n");

    for(uint64_t i = 0; dos64_debug_module(i, &info) >= 0; i++)
        printf("%016llX  %8llX  %-12s %s\n", (unsigned long long)info.address, (unsigned long long)info.bytes,
               info.name, info.path);

    return true;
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

            if(event->error_code & DOS64_DEBUG_WATCH_SYSTEM) printf(", by a system call");

            printf("\n");
            return true;
        }
        default:
            return false;
    }
}