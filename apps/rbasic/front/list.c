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
 * @file list.c
 * @brief Lists a parsed line as QBasic re-lists it, and writes its numbers as QBasic does (D320).
 *
 * What QBasic 1.1 does, as measured by loading and saving files and typing lines in its editor:
 *
 * - Keywords in capitals, names as last spelt, `?` as PRINT, `=>` as >=, `&17` as &O17, `ENDIF` as END IF.
 * - A space around binary operators and after commas and semicolons, none before them after an operand; none inside
 *   parentheses, after a sign, a # or a point's dash; a space before ( after a statement's word, none after a name or
 *   a function's word, but one in a procedure's header and before a call's first argument in parentheses.
 * - The blanks before the first statement are kept as typed, tabs too; a line number or a label goes to column 0
 *   and the blanks after it are kept. A statement after a colon is put at the column it was typed at if it was typed
 *   with two blanks or more before it and there is room, else one space after the colon. A ' comment keeps its column
 * if there is room, else it follows the code without a space.
 * - PRINT's items without a separator get a `;`, as does a TAB or SPC that ends a PRINT; CASE gets IS before a
 *   relation. The ELSE of an IF in one line follows a THEN or a PRINT (and the other statements that list with a
 *   space after their word) with two spaces.
 */

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "front/internal.h"

size_t rbf_format_real(double value, bool is_double, char *buf)
{
    int    digits = is_double ? 16 : 7;
    size_t n      = 0;
    if(value < 0)
    {
        buf[n++] = '-';
        value    = -value;
    }
    if(value == 0)
    {
        buf[n++] = '0';
        buf[n]   = '\0';
        return n;
    }
    char sci[48];
    snprintf(sci, sizeof(sci), "%.*e", digits - 1, value);
    // sci is d.ddddde[+-]xx: take the digits and the exponent.
    char   sig[24];
    size_t nsig = 0;
    char  *p    = sci;
    for(; *p && *p != 'e'; p++)
        if(*p != '.') sig[nsig++] = *p;
    int exp10 = atoi(p + 1);
    while(nsig > 1 && sig[nsig - 1] == '0') nsig--;

    bool fixed = exp10 >= 0 ? exp10 < digits : (-exp10 - 1) + (int)nsig <= digits;
    if(fixed && exp10 >= 0)
    {
        for(int i = 0; i <= exp10; i++) buf[n++] = (size_t)i < nsig ? sig[i] : '0';
        if(nsig > (size_t)exp10 + 1)
        {
            buf[n++] = '.';
            for(size_t i = (size_t)exp10 + 1; i < nsig; i++) buf[n++] = sig[i];
        }
    }
    else if(fixed)
    {
        buf[n++] = '.';
        for(int i = 0; i < -exp10 - 1; i++) buf[n++] = '0';
        for(size_t i = 0; i < nsig; i++) buf[n++] = sig[i];
    }
    else
    {
        buf[n++] = sig[0];
        if(nsig > 1)
        {
            buf[n++] = '.';
            for(size_t i = 1; i < nsig; i++) buf[n++] = sig[i];
        }
        n += (size_t)sprintf(buf + n, "%c%c%02d", is_double ? 'D' : 'E', exp10 < 0 ? '-' : '+', abs(exp10));
    }
    buf[n] = '\0';
    return n;
}

size_t rbf_format_number(const rbf_token *tok, char *buf)
{
    switch(tok->type)
    {
        case RB_INTEGER:
            if(tok->radix == 16) return (size_t)sprintf(buf, "&H%X", (unsigned)(uint16_t)tok->num.i);
            if(tok->radix == 8) return (size_t)sprintf(buf, "&O%o", (unsigned)(uint16_t)tok->num.i);
            return (size_t)sprintf(buf, "%d", (int)tok->num.i);
        case RB_LONG:
        {
            uint32_t u = (uint32_t)tok->num.i;
            if(tok->radix != 10)
                return (size_t)sprintf(buf, tok->radix == 16 ? "&H%lX%s" : "&O%lo%s", (unsigned long)u,
                                       u <= 0xFFFF ? "&" : "");
            bool small = tok->num.i >= -32768 && tok->num.i <= 32767;
            return (size_t)sprintf(buf, "%ld%s", (long)tok->num.i, small ? "&" : "");
        }
        case RB_SINGLE:
        {
            size_t n = rbf_format_real(tok->num.d, false, buf);
            if(!strpbrk(buf, ".E"))
            {
                buf[n++] = '!';
                buf[n]   = '\0';
            }
            return n;
        }
        default:
        {
            size_t n = rbf_format_real(tok->num.d, true, buf);
            if(!strchr(buf, 'D'))
            {
                buf[n++] = '#';
                buf[n]   = '\0';
            }
            return n;
        }
    }
}

/** The listing being built: it counts what does not fit, to return the whole length. */
typedef struct
{
    char  *buf;
    size_t size;
    size_t len;
} out;

static void put(out *o, const char *s, size_t n)
{
    for(size_t i = 0; i < n; i++, o->len++)
        if(o->len + 1 < o->size) o->buf[o->len] = s[i];
}

static void puts_(out *o, const char *s) { put(o, s, strlen(s)); }

static void spaces(out *o, size_t n)
{
    while(n--) put(o, " ", 1);
}

static const char *const punct_text[] = {
    "", "(", ")", ",", ";", ":", "#", ".", "=", "<>", "<", ">", "<=", ">=", "+", "-", "*", "/", "\\", "^",
};

static char suffix_char(uint8_t type)
{
    switch(type)
    {
        case RB_INTEGER:
            return '%';
        case RB_LONG:
            return '&';
        case RB_SINGLE:
            return '!';
        case RB_DOUBLE:
            return '#';
        case RB_STRING:
            return '$';
        default:
            return '\0';
    }
}

static bool is_punct(const rbf_token *t, rbf_punct p) { return t && t->kind == RBF_TK_PUNCT && t->v == p; }

/** True after a token that ends an operand: no space goes before a comma or a semicolon then. */
static bool ends_operand(const rbf_token *t)
{
    switch(t->kind)
    {
        case RBF_TK_NAME:
        case RBF_TK_FNNAME:
        case RBF_TK_NUMBER:
        case RBF_TK_STRING:
            return true;
        case RBF_TK_PUNCT:
            return t->v == RBF_P_RPAREN;
        case RBF_TK_KEYWORD:
        {
            // A statement's word is followed by a space (PRINT ,), a function without parentheses or a type's name
            // is not (TIMER, INTEGER).
            unsigned flags = rbf_keyword_flags((rbf_keyword)t->v);
            return (flags & RBF_KWF_NOPAREN) || !(flags & RBF_KWF_STMT);
        }
        default:
            return false;
    }
}

/** True after a token QBasic lists with a space after it: a second one goes before an ELSE or a colon. */
static bool trails(const rbf_token *t)
{
    if(is_punct(t, RBF_P_COMMA) || is_punct(t, RBF_P_SEMI) || is_punct(t, RBF_P_COLON)) return true;
    if(t->kind != RBF_TK_KEYWORD) return false;
    return t->v == RBF_KW_THEN || (rbf_keyword_flags((rbf_keyword)t->v) & RBF_KWF_TRAIL);
}

/** The spaces between two tokens of a statement. */
static size_t space_between(const rbf_token *prev, const rbf_token *cur)
{
    if(cur->flags & RBF_TF_NOSPACE) return 0;
    if(prev->kind == RBF_TK_PUNCT)
    {
        switch(prev->v)
        {
            case RBF_P_LPAREN:
            case RBF_P_HASH:
            case RBF_P_DOT:
                return 0;
            case RBF_P_PLUS:
            case RBF_P_MINUS:
                if(prev->flags & (RBF_TF_UNARY | RBF_TF_TIGHT)) return 0;
                break;
            default:
                break;
        }
    }
    if(cur->kind != RBF_TK_PUNCT) return 1;
    switch(cur->v)
    {
        case RBF_P_RPAREN:
        case RBF_P_DOT:
            return 0;
        case RBF_P_COMMA:
        case RBF_P_SEMI:
            return ends_operand(prev) ? 0 : 1;
        case RBF_P_COLON:
            return trails(prev) ? 1 : 0;
        case RBF_P_LPAREN:
            if(cur->flags & RBF_TF_SPACE) return 1;
            if(cur->flags & RBF_TF_TIGHT) return 0;
            return (prev->kind == RBF_TK_NAME || prev->kind == RBF_TK_FNNAME) ? 0 : 1;
        case RBF_P_MINUS:
            if(cur->flags & RBF_TF_TIGHT) return is_punct(prev, RBF_P_RPAREN) ? 0 : 1;
            return 1;
        default:
            return 1;
    }
}

static void put_token(out *o, const rbf_line *line, const rbf_names *names, const rbf_token *t)
{
    char buf[64];
    switch(t->kind)
    {
        case RBF_TK_KEYWORD:
            puts_(o, rbf_keyword_text((rbf_keyword)t->v));
            break;
        case RBF_TK_NAME:
        case RBF_TK_FNNAME:
        {
            const char *name = rbf_names_text(names, t->name);
            for(; *name; name++)
            {
                char c = (t->flags & RBF_TF_UPPER) ? (char)toupper((unsigned char)*name) : *name;
                put(o, &c, 1);
            }
            char c = suffix_char(t->type);
            if(c) put(o, &c, 1);
            break;
        }
        case RBF_TK_NUMBER:
            put(o, buf, rbf_format_number(t, buf));
            break;
        case RBF_TK_STRING:
            put(o, "\"", 1);
            put(o, line->pool + t->text, t->textlen);
            put(o, "\"", 1);
            break;
        case RBF_TK_PUNCT:
            puts_(o, punct_text[t->v]);
            break;
        case RBF_TK_QUOTE:
            put(o, "'", 1);
            put(o, line->pool + t->text, t->textlen);
            break;
        case RBF_TK_REM:
        case RBF_TK_DATA:
            put(o, line->pool + t->text, t->textlen);
            break;
        default:
            put(o, line->typed + t->col, t->len);
            break;
    }
}

static const rbf_token semi_token = {.kind = RBF_TK_PUNCT, .v = RBF_P_SEMI};
static const rbf_token is_token   = {.kind = RBF_TK_KEYWORD, .v = RBF_KW_IS};

static size_t list_line(const rbf_line *line, const rbf_names *names, char *buf, size_t size, uint16_t *lcols)
{
    out o = {buf, size, 0};
    if(line->error != RBF_MSG_NONE)
    {
        put(&o, line->typed, line->typed_len);
        if(size) buf[o.len < size ? o.len : size - 1] = '\0';
        return o.len;
    }

    if(line->label_kind == RBF_LABEL_NUMBER)
    {
        char num[16];
        put(&o, num, (size_t)sprintf(num, "%lu", (unsigned long)line->label));
    }
    else if(line->label_kind == RBF_LABEL_NAME)
    {
        puts_(&o, rbf_names_text(names, line->label));
        put(&o, ":", 1);
    }
    const rbf_token *first = &line->tokens[line->first];
    if(first->kind != RBF_TK_END)
    {
        if(line->label_kind != RBF_LABEL_NONE && line->indent_len == 0)
            put(&o, " ", 1);
        else
            put(&o, line->typed + line->indent, line->indent_len);
    }

    const rbf_token *prev = NULL;
    for(uint32_t i = line->first; i < line->ntokens; i++)
    {
        const rbf_token *t = &line->tokens[i];
        if(t->kind == RBF_TK_END) break;
        if(prev)
        {
            size_t n;
            if(t->kind == RBF_TK_REM || t->kind == RBF_TK_DATA)
                n = 0;
            else if(t->flags & RBF_TF_ELSE1)
                n = trails(prev) ? 2 : 1;
            else if(t->flags & RBF_TF_STMT)
            {
                bool empty = is_punct(t, RBF_P_COLON);
                n          = (t->gap <= 1 || empty || t->col <= o.len) ? 1 : t->col - o.len;
            }
            else if(t->kind == RBF_TK_QUOTE)
                n = t->col > o.len ? t->col - o.len : 0;
            else
            {
                if(t->flags & RBF_TF_SEMI)
                {
                    spaces(&o, space_between(prev, &semi_token));
                    put(&o, ";", 1);
                    prev = &semi_token;
                }
                if(t->flags & RBF_TF_IS)
                {
                    spaces(&o, space_between(prev, &is_token));
                    puts_(&o, "IS");
                    prev = &is_token;
                }
                n = space_between(prev, t);
            }
            spaces(&o, n);
        }
        if(lcols) lcols[i] = (uint16_t)o.len;
        put_token(&o, line, names, t);
        if(t->flags & RBF_TF_SEMI_AFTER) put(&o, ";", 1);
        prev = t;
    }
    if(size) buf[o.len < size ? o.len : size - 1] = '\0';
    return o.len;
}

size_t rbf_line_list(const rbf_line *line, const rbf_names *names, char *buf, size_t size)
{ return list_line(line, names, buf, size, NULL); }

char *rbf_line_list_alloc(const rbf_line *line, const rbf_names *names)
{
    size_t len = list_line(line, names, NULL, 0, NULL);
    char  *buf = malloc(len + 1);
    if(buf) list_line(line, names, buf, len + 1, NULL);
    return buf;
}

/** Sets each token's column in the listing; called once the line is parsed. */
void rbf_line_set_lcols(rbf_line *line, const rbf_names *names)
{
    uint16_t *lcols = calloc(line->ntokens, sizeof(uint16_t));
    if(!lcols) return;
    list_line(line, names, NULL, 0, lcols);
    for(uint32_t i = 0; i < line->ntokens; i++) line->tokens[i].lcol = lcols[i];
    free(lcols);
}