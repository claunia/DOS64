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
 * @file calc.c
 * @brief The arithmetic of Sapphire's Calculator accessory: keys in, the value window's text out, as the ViewMAX User
 *        Guide's chapter 6 describes the calculator accessory.
 */

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc.h"

void calc_init(calc *c) { memset(c, 0, sizeof(*c)); }

/** The number typed so far is the value; a value too large for the window is an error. */
static void check(calc *c)
{
    if(!isfinite(c->value) || fabs(c->value) >= 1e12 || !isfinite(c->total) || fabs(c->total) >= 1e12) c->error = true;
}

static double apply(calc *c, double a, char operation, double b)
{
    switch(operation)
    {
        case '+':
            return a + b;
        case '-':
            return a - b;
        case '*':
            return a * b;
        case '/':
            if(b == 0) c->error = true;
            return b == 0 ? 0 : a / b;
        default:
            return b;
    }
}

/** Finishes the number being typed: the next digit starts another. */
static void done_typing(calc *c) { c->entry[0] = '\0'; }

static void equals(calc *c)
{
    if(c->operation)
    {
        c->total     = apply(c, c->total, c->operation, c->value);
        c->value     = c->total;
        c->operation = 0;
    }

    done_typing(c);
    check(c);
}

void calc_key(calc *c, int key)
{
    if(key == CALC_C)
    {
        double memory = c->memory;

        calc_init(c);
        c->memory = memory;
        return;
    }

    if(c->error) return;

    if((key >= '0' && key <= '9') || key == '.')
    {
        size_t n = strlen(c->entry), digits = 0;

        for(size_t i = 0; i < n; i++) digits += isdigit((unsigned char)c->entry[i]) != 0;

        if(key == '.' && strchr(c->entry, '.')) return;
        if(key != '.' && digits >= CALC_DIGITS) return;

        if(!n && key == '.')
        {
            strcpy(c->entry, "0");
            n = 1;
        }

        // A leading zero gives way to the next digit.
        if(n == 1 && c->entry[0] == '0' && key != '.') n = 0;

        c->entry[n]     = (char)key;
        c->entry[n + 1] = '\0';
        c->value        = atof(c->entry);
        c->ready        = true;
        return;
    }

    switch(key)
    {
        case '+':
        case '-':
        case '*':
        case '/':
            // A second operation in a row replaces the first.
            if(c->operation && c->ready)
                c->total = apply(c, c->total, c->operation, c->value);
            else if(!c->operation)
                c->total = c->value;

            c->value     = c->total;
            c->operation = (char)key;
            c->ready     = false;
            done_typing(c);
            check(c);
            break;
        case '=':
            equals(c);
            c->ready = false;
            break;
        case '%':
            // Of the result so far when adding or subtracting; a hundredth otherwise.
            if(c->operation == '+' || c->operation == '-')
                c->value = c->total * c->value / 100;
            else
                c->value = c->value / 100;

            equals(c);
            c->ready = false;
            break;
        case CALC_SIGN:
            c->value = -c->value;

            if(c->entry[0] == '-')
                memmove(c->entry, c->entry + 1, strlen(c->entry));
            else if(c->entry[0] && strlen(c->entry) < sizeof(c->entry) - 1)
            {
                memmove(c->entry + 1, c->entry, strlen(c->entry) + 1);
                c->entry[0] = '-';
            }
            break;
        case CALC_EC:
            c->value = 0;
            c->ready = false;
            done_typing(c);
            break;
        case CALC_MC:
            c->memory = 0;
            done_typing(c);
            break;
        case CALC_MR:
            c->value = c->memory;
            c->ready = true;
            done_typing(c);
            break;
        case CALC_MPLUS:
            c->memory += c->value;
            done_typing(c);
            break;
        case CALC_MMINUS:
            c->memory -= c->value;
            done_typing(c);
            break;
        default:
            break;
    }
}

bool calc_typed(calc *c, char ch)
{
    char up = (char)toupper((unsigned char)ch), first = c->typed;

    c->typed = 0;

    // The second letter of EC, MC, MR, M+ or M-.
    if(first == 'E' && up == 'C')
    {
        calc_key(c, CALC_EC);
        return true;
    }

    if(first == 'M')
    {
        const char *names  = "CR+-";
        const int   keys[] = {CALC_MC, CALC_MR, CALC_MPLUS, CALC_MMINUS};
        const char *at     = up ? strchr(names, up) : NULL;

        if(at)
        {
            calc_key(c, keys[at - names]);
            return true;
        }
    }

    if(up == 'E' || up == 'M')
    {
        c->typed = up;
        return true;
    }

    if(up == 'C')
        calc_key(c, CALC_C);
    else if(ch == '\\')
        calc_key(c, CALC_SIGN);
    else if(ch == ',')
        calc_key(c, '.');
    else if(strchr("0123456789.+-*/=%", ch) && ch)
        calc_key(c, ch);
    else
        return false;

    return true;
}

void calc_display(const calc *c, char *out, int size)
{
    if(c->error)
    {
        snprintf(out, (size_t)size, "Error");
        return;
    }

    if(c->entry[0])
    {
        snprintf(out, (size_t)size, "%s", c->entry);
        return;
    }

    // As many decimals as the window has room for, then no trailing zeros.
    double v       = c->value;
    int    integer = fabs(v) < 1 ? 1 : (int)floor(log10(fabs(v))) + 1;
    int    places  = CALC_DIGITS - integer;

    if(places < 0) places = 0;

    snprintf(out, (size_t)size, "%.*f", places, v);

    if(strchr(out, '.'))
    {
        size_t n = strlen(out);

        while(n && out[n - 1] == '0') out[--n] = '\0';

        if(n && out[n - 1] == '.') out[--n] = '\0';
    }

    if(!strcmp(out, "-0")) snprintf(out, (size_t)size, "0");
}

bool calc_memory(const calc *c) { return c->memory != 0; }