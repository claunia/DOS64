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
 * @file redirect.c
 * @brief Redirection in a 4DOS command: what it is, and the command without it.
 */

#include <string.h>

#include <shell/redirect.h>

static bool is_blank(char c) { return c == ' ' || c == '\t'; }

/** Reads a file name at @p *at into @p out: quoted, or to the next blank or redirection character. */
static shell_status file_name(const char *text, size_t length, size_t *at, const shell_syntax *syntax, char *out)
{
    size_t n = 0;

    while(*at < length && is_blank(text[*at])) (*at)++;

    if(*at < length && text[*at] == '"' && !syntax->no_quotes)
    {
        (*at)++;

        while(*at < length && text[*at] != '"')
        {
            if(n + 1 >= SHELL_PATH_MAX) return SHELL_TOO_COMPLEX;

            out[n++] = text[(*at)++];
        }

        if(*at == length) return SHELL_UNBALANCED;

        (*at)++;
    }
    else
        while(*at < length && !is_blank(text[*at]) && text[*at] != '<' && text[*at] != '>')
        {
            if(text[*at] == syntax->escape && *at + 1 < length) (*at)++;

            if(n + 1 >= SHELL_PATH_MAX) return SHELL_TOO_COMPLEX;

            out[n++] = text[(*at)++];
        }

    out[n] = '\0';

    return n ? SHELL_OK : SHELL_EMPTY;
}

shell_status shell_redirections(const char *text, size_t length, const shell_syntax *syntax, char *rest, size_t size,
                                shell_redirection *redirection)
{
    size_t at = 0, used = 0;
    char   quote = 0;

    memset(redirection, 0, sizeof(*redirection));

    while(at < length)
    {
        char         c       = text[at];
        shell_status status  = SHELL_OK;
        bool         handled = false;

        if(!quote && c == syntax->escape && at + 1 < length)
        {
            if(used + 2 >= size) return SHELL_TOO_COMPLEX;

            rest[used++] = text[at++];
            rest[used++] = text[at++];
            continue;
        }

        if(quote)
        {
            if(c == quote) quote = 0;
        }
        else if((c == '"' || c == '`') && !syntax->no_quotes)
            quote = c;
        else if(c == '<')
        {
            handled = true;
            at++;
            status = file_name(text, length, &at, syntax, redirection->input);
        }
        else if(c == '>')
        {
            handled = true;

            bool append = at + 1 < length && text[at + 1] == '>';

            at += append ? 2 : 1;

            bool errors = at < length && text[at] == '&';
            bool only   = errors && at + 1 < length && text[at + 1] == '>';

            at += only ? 2 : errors ? 1 : 0;

            if(at < length && text[at] == '!')
            {
                redirection->clobber = true;
                at++;
            }

            if(only)
            {
                redirection->errors_append = append;
                status                     = file_name(text, length, &at, syntax, redirection->errors);
            }
            else
            {
                redirection->append     = append;
                redirection->errors_too = errors;
                status                  = file_name(text, length, &at, syntax, redirection->output);
            }
        }

        if(status != SHELL_OK) return status;

        if(handled) continue;

        if(used + 1 >= size) return SHELL_TOO_COMPLEX;

        rest[used++] = text[at++];
    }

    if(quote) return SHELL_UNBALANCED;

    // Blanks the redirections left at the end.
    while(used && is_blank(rest[used - 1])) used--;

    rest[used] = '\0';

    return SHELL_OK;
}