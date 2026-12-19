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
 * @file parse.c
 * @brief The 4DOS command line parser: separators, conditions, pipes and groups.
 *
 * Recursive descent over: sequence := condition (SEP condition)*; condition := pipeline ((&& | ||) pipeline)*; pipeline
 * := simple ((| | |&) simple)*; simple := ( sequence ) trailing text | command. Inside a command, double quotes, back
 * quotes, the escape character and parentheses protect what they hold, so that IF ... ( ... ) keeps its group for IF to
 * parse.
 */

#include <string.h>

#include <shell/parse.h>

#define CTRL_X 0x18

void shell_syntax_default(shell_syntax *syntax)
{
    syntax->separator = '^';
    syntax->escape    = CTRL_X;
    syntax->parameter = '&';
    syntax->no_quotes = false;
}

typedef struct
{
    const char         *line;
    size_t              length;
    size_t              at;
    const shell_syntax *syntax;
    shell_node         *nodes;
    size_t              capacity;
    size_t              used;
    shell_status        status;
    int                 depth;  ///< Of open groups.
} parser;

static bool is_blank(char c) { return c == ' ' || c == '\t'; }

static void skip_blanks(parser *p)
{
    while(p->at < p->length && is_blank(p->line[p->at])) p->at++;
}

static bool at(const parser *p, const char *token)
{
    size_t n = strlen(token);

    return p->length - p->at >= n && !memcmp(p->line + p->at, token, n);
}

static shell_node *node(parser *p, shell_kind kind)
{
    if(p->used == p->capacity)
    {
        p->status = SHELL_TOO_COMPLEX;
        return NULL;
    }

    shell_node *n = &p->nodes[p->used++];

    memset(n, 0, sizeof(*n));
    n->kind = kind;

    return n;
}

/** Whether the command text ends here: a separator, condition, pipe, or the ) of a group being parsed. */
static bool ends_command(const parser *p)
{
    char c = p->line[p->at];

    return c == p->syntax->separator || c == '|' || at(p, "&&") || (c == ')' && p->depth > 0);
}

/** The text of one command: to the next unprotected separator, condition, pipe or group end. */
static void command_text(parser *p, const char **text, size_t *length)
{
    size_t start       = p->at;
    int    parentheses = 0;
    char   quote       = 0;
    bool   counting    = true;  ///< Parentheses pair up; when one is left open, it was only text.

    while(p->at < p->length)
    {
        char c = p->line[p->at];

        if(c == p->syntax->escape && p->at + 1 < p->length)
        {
            p->at += 2;
            continue;
        }

        if(quote)
        {
            if(c == quote) quote = 0;
        }
        else if((c == '"' || c == '`') && !p->syntax->no_quotes)
            quote = c;
        else if(c == '(' && counting)
            parentheses++;
        else if(c == ')' && parentheses)
            parentheses--;
        else if(!parentheses && (ends_command(p) || (c == ')' && p->depth > 0)))
            break;

        // A ) outside a group that closes nothing is text, as in "echo a)". A redirection's & (>&, >&>) or a
        // pipe's (|&) is not a condition.
        p->at++;

        if(p->at == p->length && parentheses && !quote && counting)
        {
            // A ( left open is text too, as in "rem (a": the command is read again without pairing them.
            p->at       = start;
            parentheses = 0;
            counting    = false;
        }
    }

    if(quote) p->status = SHELL_UNBALANCED;

    size_t end = p->at;

    while(end > start && is_blank(p->line[end - 1])) end--;

    *text   = p->line + start;
    *length = end - start;
}

static shell_node *sequence(parser *p);

static shell_node *simple(parser *p)
{
    skip_blanks(p);

    if(p->at < p->length && p->line[p->at] == '(')
    {
        p->at++;
        p->depth++;

        shell_node *group = node(p, SHELL_GROUP);

        if(!group) return NULL;

        group->body = sequence(p);

        if(p->status != SHELL_OK) return NULL;

        if(p->at >= p->length || p->line[p->at] != ')')
        {
            p->status = SHELL_UNBALANCED;
            return NULL;
        }

        p->at++;
        p->depth--;

        if(!group->body)
        {
            p->status = SHELL_EMPTY;
            return NULL;
        }

        // What follows the ), such as a redirection, belongs to the group.
        skip_blanks(p);
        command_text(p, &group->text, &group->length);

        return group;
    }

    const char *text;
    size_t      length;

    command_text(p, &text, &length);

    if(p->status != SHELL_OK || !length) return NULL;

    shell_node *command = node(p, SHELL_COMMAND);

    if(command)
    {
        command->text   = text;
        command->length = length;
    }

    return command;
}

static shell_node *pipeline(parser *p)
{
    shell_node *left = simple(p);

    while(p->status == SHELL_OK && p->at < p->length && p->line[p->at] == '|' && !at(p, "||"))
    {
        bool errors = p->at + 1 < p->length && p->line[p->at + 1] == '&';

        p->at += errors ? 2 : 1;

        shell_node *right = simple(p);

        if(p->status != SHELL_OK) return NULL;

        if(!left || !right)
        {
            p->status = SHELL_EMPTY;
            return NULL;
        }

        shell_node *pipe = node(p, SHELL_PIPE);

        if(!pipe) return NULL;

        pipe->left        = left;
        pipe->right       = right;
        pipe->pipe_errors = errors;
        left              = pipe;
    }

    return left;
}

static shell_node *condition(parser *p)
{
    shell_node *left = pipeline(p);

    while(p->status == SHELL_OK && (at(p, "&&") || at(p, "||")))
    {
        shell_kind kind = p->line[p->at] == '&' ? SHELL_AND : SHELL_OR;

        p->at += 2;

        shell_node *right = pipeline(p);

        if(p->status != SHELL_OK) return NULL;

        if(!left || !right)
        {
            p->status = SHELL_EMPTY;
            return NULL;
        }

        shell_node *both = node(p, kind);

        if(!both) return NULL;

        both->left  = left;
        both->right = right;
        left        = both;
    }

    return left;
}

static shell_node *sequence(parser *p)
{
    shell_node *left = condition(p);

    while(p->status == SHELL_OK && p->at < p->length && p->line[p->at] == p->syntax->separator)
    {
        p->at++;

        // An empty command between separators, or at the end, is passed over, as 4DOS does.
        shell_node *right = condition(p);

        if(p->status != SHELL_OK) return NULL;

        if(!left)
        {
            left = right;
            continue;
        }

        if(!right) continue;

        shell_node *both = node(p, SHELL_SEQUENCE);

        if(!both) return NULL;

        both->left  = left;
        both->right = right;
        left        = both;
    }

    return left;
}

shell_status shell_parse(const char *line, size_t length, const shell_syntax *syntax, shell_node *nodes,
                         size_t capacity, shell_node **root)
{
    parser p = {line, length, 0, syntax, nodes, capacity, 0, SHELL_OK, 0};

    *root = sequence(&p);

    if(p.status == SHELL_OK && p.at < p.length) p.status = SHELL_UNBALANCED;  // A stray ).

    if(p.status != SHELL_OK) *root = NULL;

    return p.status;
}