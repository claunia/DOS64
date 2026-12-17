// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file fnmatch.c
 * @brief fnmatch(): shell patterns, with *, ? and bracket expressions.
 */

#include <ctype.h>
#include <fnmatch.h>
#include <stdbool.h>

static bool separator(char c, int flags) { return c == '/' || (c == '\\' && (flags & FNM_NOESCAPE)); }

static int fold(int c, int flags) { return flags & FNM_CASEFOLD ? tolower(c) : c; }

/** Matches @p c against the bracket expression after '[' at @p p; the expression's end goes to @p end. */
static bool bracket(const char *p, char c, int flags, const char **end)
{
    bool negate = *p == '!' || *p == '^';
    bool found  = false;

    if(negate) p++;

    // A ']' first is a member, not the end.
    for(bool first = true; *p && (first || *p != ']'); first = false)
    {
        char low = *p++;

        if(low == '\\' && !(flags & FNM_NOESCAPE) && *p) low = *p++;

        char high = low;

        if(*p == '-' && p[1] && p[1] != ']')
        {
            high = p[1];
            p += 2;

            if(high == '\\' && !(flags & FNM_NOESCAPE) && *p) high = *p++;
        }

        if(fold(c, flags) >= fold(low, flags) && fold(c, flags) <= fold(high, flags)) found = true;
    }

    if(*p != ']') return false;  // Unterminated: no match, as '[' would have to be literal.

    *end = p + 1;
    return found != negate;
}

static int match(const char *p, const char *s, int flags, bool start)
{
    for(;;)
    {
        // A leading period is matched only by a period.
        if((flags & FNM_PERIOD) && start && *s == '.' && *p != '.') return FNM_NOMATCH;

        switch(*p)
        {
            case '\0':
                return *s ? FNM_NOMATCH : 0;
            case '?':
                if(!*s || ((flags & FNM_PATHNAME) && separator(*s, flags))) return FNM_NOMATCH;
                p++;
                s++;
                break;
            case '*':
                while(*p == '*') p++;

                for(;; s++)
                {
                    if(!match(p, s, flags, false)) return 0;
                    if(!*s || ((flags & FNM_PATHNAME) && separator(*s, flags))) return FNM_NOMATCH;
                }
            case '[':
            {
                const char *end;

                if(!*s || ((flags & FNM_PATHNAME) && separator(*s, flags)) || !bracket(p + 1, *s, flags, &end))
                    return FNM_NOMATCH;

                p = end;
                s++;
                break;
            }
            case '\\':
                if(!(flags & FNM_NOESCAPE) && p[1]) p++;
                __attribute__((fallthrough));
            default:
                if(separator(*p, flags) && (flags & FNM_PATHNAME))
                {
                    if(!separator(*s, flags)) return FNM_NOMATCH;
                    p++;
                    s++;
                    start = true;
                    continue;
                }

                if(fold(*p, flags) != fold(*s, flags)) return FNM_NOMATCH;
                p++;
                s++;
                break;
        }

        start = false;
    }
}

int fnmatch(const char *pattern, const char *string, int flags) { return match(pattern, string, flags, true); }