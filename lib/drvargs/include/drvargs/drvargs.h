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
 * @file drvargs.h
 * @brief Reads a driver's command line of switches, refusing anything else.
 *
 * Most of DOS64's drivers take switches only, as /Q: what followed the driver's name on its DEVICE= or IFS= line, or
 * after DEVLOAD. A word that is not one of the driver's switches makes the driver refuse to load, which it tells the
 * kernel with DOS64_E_INVALID_PARAMETER, saying nothing itself: the kernel and DEVLOAD then say "Unknown or incorrect
 * parameter in command line". It is all in this header, as drivers are built apart, each of its own sources.
 */

#ifndef DOS64_DRVARGS_H
#define DOS64_DRVARGS_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A switch a driver takes: its name, without the slash, in upper case, and what it sets, or NULL for none. */
    typedef struct
    {
        const char *name;
        bool       *set;
    } drvargs_switch;

    /** Whether @p c ends a word of the command line: its end, a blank, or the next switch's slash. */
    static inline bool drvargs_word_end(char c) { return c == 0 || c == ' ' || c == '\t' || c == '/'; }

    /**
     * Whether the text at @p s, after a switch's slash, is @p name, as a whole word, whatever its case: the length of
     * the name then, 0 otherwise.
     */
    static inline unsigned drvargs_is(const char *s, const char *name)
    {
        unsigned n = 0;

        for(; name[n]; n++)
        {
            char c = s[n];

            if(c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');

            if(c != name[n]) return 0;
        }

        return drvargs_word_end(s[n]) ? n : 0;
    }

    /**
     * Reads @p arguments, NULL for none, made only of the switches of @p switches, whose last entry has no name:
     * each written /NAME or -NAME, whatever its case, separated by blanks or not. Sets what each switch found sets.
     * False when any word is not one of them, or is not a switch at all.
     */
    static inline bool drvargs_switches(const char *arguments, const drvargs_switch *switches)
    {
        const char *s = arguments ? arguments : "";

        for(;;)
        {
            while(*s == ' ' || *s == '\t') s++;

            if(!*s) return true;

            if(*s != '/' && *s != '-') return false;

            s++;

            unsigned              length = 0;
            const drvargs_switch *w      = switches;

            for(; w && w->name; w++)
                if((length = drvargs_is(s, w->name)) != 0) break;

            if(!length) return false;

            if(w->set) *w->set = true;

            s += length;
        }
    }

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRVARGS_H