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
 * @file colour.c
 * @brief The syntax class of each column of a line, from the front end's tokens and tree (D329).
 *
 * A token's class covers it and the blanks after it, up to the next token. Keywords are statements and clauses,
 * types (INTEGER, LONG, SINGLE, DOUBLE, STRING, ANY), operators (AND, OR, NOT, XOR, EQV, IMP, MOD) or functions; the
 * tree tells a function that is also a statement (SCREEN, PLAY, MID$) by its BUILTIN node, and labels by their LABEL
 * nodes, which GOTO, GOSUB, RESTORE, RESUME, RETURN, RUN and the THEN of a line number point at. A comment is a
 * comment to the end of the line but for a metacommand in it ($STATIC, $DYNAMIC). DATA's items are numbers, strings or
 * names, as EDIT colours them. A line with a syntax error is the error's colour whole: its error may be past its end.
 */

#include "edit/edit.h"

#include <ctype.h>
#include <string.h>

/** A keyword's class, without its tree. */
static uint8_t keyword_class(rbf_keyword kw)
{
    switch(kw)
    {
        case RBF_KW_INTEGER:
        case RBF_KW_LONG:
        case RBF_KW_SINGLE:
        case RBF_KW_DOUBLE:
        case RBF_KW_STRING:
        case RBF_KW_ANY:
            return RBE_CLASS_TYPE;
        case RBF_KW_AND:
        case RBF_KW_OR:
        case RBF_KW_NOT:
        case RBF_KW_XOR:
        case RBF_KW_EQV:
        case RBF_KW_IMP:
        case RBF_KW_MOD:
            return RBE_CLASS_OPERATOR;
        default:
            break;
    }

    unsigned flags = rbf_keyword_flags(kw);

    return (flags & RBF_KWF_FUNC) && !(flags & RBF_KWF_STMT) ? RBE_CLASS_FUNCTION : RBE_CLASS_KEYWORD;
}

/** The classes the tree gives tokens: functions and labels. */
static void walk(const rbf_node *n, uint8_t *token_class, uint32_t ntokens)
{
    if(!n) return;

    if(n->kind == RBF_N_BUILTIN && n->tok < ntokens) token_class[n->tok] = RBE_CLASS_FUNCTION;
    if(n->kind == RBF_N_LABEL && n->tok < ntokens) token_class[n->tok] = RBE_CLASS_LABEL;

    for(uint32_t i = 0; i < n->nkids; i++) walk(n->kids[i], token_class, ntokens);
}

static void fill(uint8_t *classes, size_t width, size_t from, size_t to, uint8_t cls)
{
    for(size_t c = from; c < to && c < width; c++) classes[c] = cls;
}

/** A comment from @p from: its metacommands apart. */
static void comment(const char *text, size_t len, size_t from, uint8_t *classes, size_t width)
{
    fill(classes, width, from, width, RBE_CLASS_COMMENT);

    for(size_t i = from; i < len; i++)
    {
        static const char *const metas[] = {"$STATIC", "$DYNAMIC", "$INCLUDE"};

        if(text[i] != '$') continue;

        for(size_t m = 0; m < sizeof(metas) / sizeof(metas[0]); m++)
        {
            size_t n = strlen(metas[m]);

            if(i + n <= len && rbe_match(text, len, i, metas[m], 0))
            {
                fill(classes, width, i, i + n, RBE_CLASS_DIRECTIVE);
                i += n - 1;
                break;
            }
        }
    }
}

/** DATA's items from @p from: strings, numbers, and names for the rest. */
static void data_items(const char *text, size_t len, size_t from, uint8_t *classes, size_t width)
{
    size_t i = from;

    while(i < len && text[i] != ':')
    {
        char c = text[i];

        if(c == '"')
        {
            size_t start = i++;

            while(i < len && text[i] != '"') i++;

            if(i < len) i++;

            fill(classes, width, start, i, RBE_CLASS_STRING);
        }
        else if(c == ',')
        {
            fill(classes, width, i, i + 1, RBE_CLASS_OPERATOR);
            i++;
        }
        else if(c == ' ')
            i++;
        else
        {
            size_t start  = i;
            bool   number = true;

            while(i < len && text[i] != ',' && text[i] != ':')
            {
                char d = text[i];

                if(!(isdigit((unsigned char)d) || d == '.' || d == '-' || d == '+' || d == 'E' || d == 'e' ||
                     d == 'D' || d == 'd' || d == ' ' || d == '&' || d == 'H' || d == 'h' || d == '#' || d == '!'))
                    number = false;

                i++;
            }

            fill(classes, width, start, i, number ? RBE_CLASS_NUMBER : RBE_CLASS_NAME);
        }
    }
}

void rbe_colour_line(const rbf_line *line, const char *text, size_t len, bool typed, bool show_error, uint8_t *classes,
                     size_t width)
{
    memset(classes, RBE_CLASS_NAME, width);

    if(!line || !line->tokens) return;

    uint8_t  local[512];
    uint32_t ntokens = line->ntokens < sizeof(local) ? line->ntokens : (uint32_t)sizeof(local);

    for(uint32_t i = 0; i < ntokens; i++)
    {
        const rbf_token *t = &line->tokens[i];

        switch(t->kind)
        {
            case RBF_TK_KEYWORD:
                local[i] = t->v == RBF_KW_REM ? RBE_CLASS_COMMENT : keyword_class((rbf_keyword)t->v);
                break;
            case RBF_TK_NUMBER:
                local[i] = RBE_CLASS_NUMBER;
                break;
            case RBF_TK_STRING:
                local[i] = RBE_CLASS_STRING;
                break;
            case RBF_TK_PUNCT:
            case RBF_TK_BAD:
                local[i] = RBE_CLASS_OPERATOR;
                break;
            case RBF_TK_REM:
            case RBF_TK_QUOTE:
                local[i] = RBE_CLASS_COMMENT;
                break;
            case RBF_TK_DATA:
                local[i] = RBE_CLASS_NAME;
                break;
            default:
                local[i] = RBE_CLASS_NAME;
                break;
        }

        // A line number or a label first on the line, and its colon.
        if(line->error == RBF_MSG_NONE && i < line->first && line->label_kind != RBF_LABEL_NONE)
            local[i] = RBE_CLASS_LABEL;
    }

    if(line->body) walk(line->body, local, ntokens);

    for(uint32_t i = 0; i < ntokens; i++)
    {
        const rbf_token *t = &line->tokens[i];

        if(t->kind == RBF_TK_END) break;

        size_t start = typed ? t->col : t->lcol;
        size_t end   = width;

        if(i + 1 < ntokens && line->tokens[i + 1].kind != RBF_TK_END)
            end = typed ? line->tokens[i + 1].col : line->tokens[i + 1].lcol;

        if(local[i] == RBE_CLASS_COMMENT)
        {
            comment(text, len, start, classes, width);
            break;
        }

        fill(classes, width, start, end, local[i]);

        // DATA's items, as typed or listed.
        if(t->kind == RBF_TK_DATA) data_items(text, end < len ? end : len, start, classes, width);
    }

    // A line with an error is the error's colour, its tokens not trusted, so that it shows wherever the error is.
    if(show_error && line->error != RBF_MSG_NONE) fill(classes, width, 0, width, RBE_CLASS_ERROR);
}

void rbe_colour(const rbe_view *v, uint32_t line, uint8_t *classes, size_t width)
{
    char   text[RBE_LINE_MAX * 2 + 2];
    size_t len = rbe_line_text(v, line, text, sizeof(text));

    // The line being typed: parsed as it is now, in names of its own, its error not shown until it is checked.
    if(line == v->cursor.line && v->loaded && v->changed)
    {
        rbf_names *names = rbf_names_new();
        rbf_line  *typed =
            names ? rbf_line_parse(names, text, len, v->proc->kind == RBF_KW_NONE ? 0 : RBF_CTX_PROC) : NULL;

        rbe_colour_line(typed, text, len, true, false, classes, width);
        rbf_line_free(typed);
        rbf_names_free(names);
        return;
    }

    const rbf_line *l = rbe_line(v, line);

    rbe_colour_line(l, text, len, !l || l->error != RBF_MSG_NONE, true, classes, width);
}