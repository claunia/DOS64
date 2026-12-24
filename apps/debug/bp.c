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
 * @file bp.c
 * @brief DEBUG's breakpoints (D379): .BP place [IF expr] [HITS n], .BL, .BC n|*, .BD n|* and .BE n|*.
 *
 * The table says where the breakpoints are and what each one does when the program reaches it; DEBUG puts their INT 3
 * in for each run and takes them out again (debug.c), so that memory shows the program's own bytes between runs.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "bp.h"

#define TEXT_SIZE 512

// ----- Parsing

static const char *skip(const char *p)
{
    while(*p == ' ' || *p == '\t') p++;

    return p;
}

/** Whether the word at @p p is @p keyword, in any case, followed by a blank or the end. */
static bool keyword_at(const char *p, const char *keyword)
{
    size_t n = strlen(keyword);

    for(size_t i = 0; i < n; i++)
        if(toupper((unsigned char)p[i]) != keyword[i]) return false;

    return !p[n] || p[n] == ' ' || p[n] == '\t';
}

/** A C number, decimal or 0x hexadecimal, of the @p length characters at @p p. */
static bool c_number(const char *p, size_t length, uint64_t *value)
{
    char  text[32];
    char *end;

    if(!length || length >= sizeof(text) || !isdigit((unsigned char)*p)) return false;

    memcpy(text, p, length);
    text[length] = 0;
    *value       = strtoull(text, &end, 0);

    return !*end;
}

/** Splits "file:line", the last colon followed by digits alone. */
static bool file_line(const char *text, char *file, size_t size, uint32_t *line)
{
    const char *colon = strrchr(text, ':');

    if(!colon || colon == text || !colon[1] || (size_t)(colon - text) >= size) return false;

    for(const char *d = colon + 1; *d; d++)
        if(!isdigit((unsigned char)*d)) return false;

    memcpy(file, text, (size_t)(colon - text));
    file[colon - text] = 0;
    *line              = (uint32_t)strtoul(colon + 1, NULL, 10);
    return true;
}

// ----- Places

static void add_address(breakpoint *bp, uint64_t address)
{
    for(size_t i = 0; i < bp->address_count; i++)
        if(bp->addresses[i] == address) return;

    if(bp->address_count < BP_PLACES) bp->addresses[bp->address_count++] = address;
}

static int compare_addresses(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;

    return x < y ? -1 : x > y;
}

/** Finds the breakpoint's places in the images loaded. */
static void resolve_one(breakpoint *bp, const src_session *session)
{
    char     file[BP_PLACE_SIZE];
    uint32_t line;
    uint64_t address;

    bp->address_count = 0;

    // A C number is an address; @ may come before a name or a line, as in the single-letter commands.
    const char *place = bp->place[0] == '@' ? bp->place + 1 : bp->place;

    if(place == bp->place && c_number(place, strlen(place), &address))
    {
        add_address(bp, address);
        return;
    }

    if(file_line(place, file, sizeof(file), &line))
    {
        for(size_t i = 0; i < session->count; i++)
        {
            const src_image *image = &session->images[i];
            uint64_t         found[BP_PLACES];
            size_t           count = dbg_line_addresses(&image->info, file, line, found, BP_PLACES, NULL);

            for(size_t k = 0; k < count && k < BP_PLACES; k++) add_address(bp, found[k] + image->bias);
        }
    }
    else
    {
        for(size_t i = 0; i < session->count; i++)
        {
            const src_image    *image = &session->images[i];
            const dbg_info     *info  = &image->info;
            const dbg_function *f     = dbg_function_named(info, place);

            // The end of its prologue, then each place it was inlined at.
            if(f) add_address(bp, dbg_function_body(info, f) + image->bias);

            for(size_t k = 0; k < info->function_count; k++)
            {
                const dbg_function *g = &info->functions[k];

                if(g->inlined && g->name && !strcmp(g->name, place)) add_address(bp, g->entry + image->bias);
            }

            // Without debugging information, an export of that name.
            if(!f)
                for(size_t s = 0; s < info->symbol_count; s++)
                    if(info->symbols[s].kind != DBG_SYMBOL_DATA && !strcmp(info->symbols[s].name, place))
                    {
                        add_address(bp, info->symbols[s].address + image->bias);
                        break;
                    }
        }
    }

    qsort(bp->addresses, bp->address_count, sizeof(bp->addresses[0]), compare_addresses);
}

void bp_resolve(bp_table *table, const src_session *session)
{
    for(size_t i = 0; i < BP_MAX; i++)
        if(table->list[i].number) resolve_one(&table->list[i], session);
}

size_t bp_addresses(const bp_table *table, uint64_t *out, size_t max)
{
    size_t count = 0;

    for(size_t i = 0; i < BP_MAX; i++)
    {
        const breakpoint *bp = &table->list[i];

        if(!bp->number || !bp->enabled) continue;

        for(size_t k = 0; k < bp->address_count; k++)
        {
            bool seen = false;

            for(size_t n = 0; n < count && n < max; n++) seen |= out[n] == bp->addresses[k];

            if(seen) continue;
            if(count < max) out[count] = bp->addresses[k];

            count++;
        }
    }

    return count;
}

breakpoint *bp_at(bp_table *table, uint64_t address)
{
    for(size_t i = 0; i < BP_MAX; i++)
    {
        breakpoint *bp = &table->list[i];

        if(!bp->number || !bp->enabled) continue;

        for(size_t k = 0; k < bp->address_count; k++)
            if(bp->addresses[k] == address) return bp;
    }

    return NULL;
}

bp_decision bp_hit(bp_table *table, uint64_t address, bp_truth truth, void *user, FILE *out)
{
    bp_decision decision = BP_NOT_ONE;

    // Breakpoints of the same address are each counted; the first that stops says so.
    for(size_t i = 0; i < BP_MAX; i++)
    {
        breakpoint *bp   = &table->list[i];
        bool        here = false;

        if(!bp->number || !bp->enabled) continue;

        for(size_t k = 0; k < bp->address_count; k++) here |= bp->addresses[k] == address;

        if(!here) continue;

        if(decision == BP_NOT_ONE) decision = BP_GO_ON;

        if(bp->condition[0])
        {
            bool holds;
            char error[TEXT_SIZE];

            if(!truth(user, bp->condition, &holds, error, sizeof(error)))
            {
                fprintf(out, "Breakpoint %u: cannot evaluate %s: %s\n", bp->number, bp->condition, error);
                decision = BP_STOP;
                continue;
            }

            if(!holds) continue;
        }

        bp->hits++;

        if(bp->hits < bp->wanted) continue;

        if(decision != BP_STOP) fprintf(out, "Breakpoint %u, hit %llu\n", bp->number, (unsigned long long)bp->hits);

        decision = BP_STOP;
    }

    return decision;
}

// ----- Commands

static void show_place(const src_session *session, uint64_t address, FILE *out)
{
    char             name[TEXT_SIZE];
    const src_image *image = src_image_at(session, address);
    dbg_line         line;

    fprintf(out, "%016llX", (unsigned long long)address);

    if(src_symbolize(session, address, name, sizeof(name))) fprintf(out, "  %s", name);

    if(image && dbg_line_at(&image->info, address - image->bias, &line) && line.file)
        fprintf(out, "  %s:%u", line.file, (unsigned)line.line);
}

static void show_breakpoint(const src_session *session, const breakpoint *bp, FILE *out)
{
    fprintf(out, "%-3u %s  %s", bp->number, bp->enabled ? "enabled " : "disabled", bp->place);

    if(bp->condition[0]) fprintf(out, " IF %s", bp->condition);
    if(bp->wanted > 1) fprintf(out, " HITS %llu", (unsigned long long)bp->wanted);

    fprintf(out, "  hits %llu%s\n", (unsigned long long)bp->hits, bp->address_count ? "" : "  pending");

    for(size_t k = 0; k < bp->address_count; k++)
    {
        fprintf(out, "      ");
        show_place(session, bp->addresses[k], out);
        fprintf(out, "\n");
    }
}

/** .BP place [IF expr] [HITS n] */
static bool command_set(bp_table *table, const src_session *session, const char *p, FILE *out)
{
    char     place[BP_PLACE_SIZE], condition[BP_CONDITION_SIZE] = "";
    uint64_t wanted = 1;
    size_t   n      = strcspn(p, " \t");

    if(!n || n >= sizeof(place)) return false;

    memcpy(place, p, n);
    place[n] = 0;
    p        = skip(p + n);

    if(keyword_at(p, "IF"))
    {
        const char *start = skip(p + 2), *end = start;

        // The condition runs to HITS, or to the end.
        while(*end && !((end[-1] == ' ' || end[-1] == '\t') && keyword_at(end, "HITS"))) end++;

        size_t length = (size_t)(end - start);

        while(length && (start[length - 1] == ' ' || start[length - 1] == '\t')) length--;

        if(!length || length >= sizeof(condition)) return false;

        memcpy(condition, start, length);
        condition[length] = 0;
        p                 = end;
    }

    if(keyword_at(p, "HITS"))
    {
        const char *start = skip(p + 4);
        size_t      count = strcspn(start, " \t");

        if(!c_number(start, count, &wanted) || !wanted) return false;

        p = skip(start + count);
    }

    if(*p) return false;

    breakpoint *bp = NULL;

    for(size_t i = 0; i < BP_MAX && !bp; i++)
        if(!table->list[i].number) bp = &table->list[i];

    if(!bp)
    {
        fprintf(out, "All %d breakpoints are in use\n", BP_MAX);
        return true;
    }

    memset(bp, 0, sizeof(*bp));
    snprintf(bp->place, sizeof(bp->place), "%s", place);
    snprintf(bp->condition, sizeof(bp->condition), "%s", condition);
    bp->wanted  = wanted;
    bp->enabled = true;
    bp->number  = table->next ? table->next : 1;
    table->next = bp->number + 1;
    resolve_one(bp, session);

    if(!bp->address_count)
    {
        fprintf(out, "Breakpoint %u pending: %s is in no image loaded\n", bp->number, bp->place);
        return true;
    }

    fprintf(out, "Breakpoint %u at ", bp->number);
    show_place(session, bp->addresses[0], out);

    if(bp->address_count > 1) fprintf(out, ", and %zu more places", bp->address_count - 1);

    fprintf(out, "\n");
    return true;
}

static bool command_list(bp_table *table, const src_session *session, const char *p, FILE *out)
{
    bool any = false;

    if(*p) return false;

    for(size_t i = 0; i < BP_MAX; i++)
        if(table->list[i].number)
        {
            show_breakpoint(session, &table->list[i], out);
            any = true;
        }

    if(!any) fprintf(out, "No breakpoints\n");

    return true;
}

typedef enum
{
    CHANGE_CLEAR,
    CHANGE_DISABLE,
    CHANGE_ENABLE,
} change;

/** .BC, .BD and .BE: a breakpoint's number, or * for all. */
static bool command_change(bp_table *table, const char *p, change what, FILE *out)
{
    uint64_t number = 0;
    bool     all    = *p == '*' && !*skip(p + 1);

    if(!all && !c_number(p, strlen(p), &number)) return false;

    bool found = false;

    for(size_t i = 0; i < BP_MAX; i++)
    {
        breakpoint *bp = &table->list[i];

        if(!bp->number || (!all && bp->number != number)) continue;

        found = true;

        if(what == CHANGE_CLEAR)
            bp->number = 0;
        else
            bp->enabled = what == CHANGE_ENABLE;
    }

    if(!found && !all) fprintf(out, "No breakpoint %llu\n", (unsigned long long)number);

    return true;
}

bool bp_command(bp_table *table, const src_session *session, const char *line, FILE *out)
{
    const char *p = skip(line);

    if(*p != '.') return false;

    p++;

    size_t word = 0;

    while(isalpha((unsigned char)p[word])) word++;

    if(word != 2 || toupper((unsigned char)p[0]) != 'B') return false;

    char        letter = (char)toupper((unsigned char)p[1]);
    const char *args   = skip(p + 2);
    char        text[TEXT_SIZE];
    size_t      length = strlen(args);

    // Without the blanks after it.
    while(length && (args[length - 1] == ' ' || args[length - 1] == '\t')) length--;

    if(length >= sizeof(text)) return false;

    memcpy(text, args, length);
    text[length] = 0;

    switch(letter)
    {
        case 'P':
            return command_set(table, session, text, out);
        case 'L':
            return command_list(table, session, text, out);
        case 'C':
            return command_change(table, text, CHANGE_CLEAR, out);
        case 'D':
            return command_change(table, text, CHANGE_DISABLE, out);
        case 'E':
            return command_change(table, text, CHANGE_ENABLE, out);
        default:
            return false;
    }
}