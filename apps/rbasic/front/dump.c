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
 * @file dump.c
 * @brief Writes a line's tree as compact text, so that the tests read as what they check (D320).
 *
 * A node is `(kind :flag ... KEYWORD name "text" kids...)`, an omitted part is `nil`, a number is written as QBasic
 * lists it, a binary operator is `(+ a b)`, a built-in function `(CHR$ (num 65))`, PRINT's separators `;` and `,`.
 */

#include <stdio.h>
#include <string.h>

#include "front/internal.h"

typedef struct
{
    char  *buf;
    size_t size;
    size_t len;
} out;

static void put(out *o, const char *s)
{
    for(; *s; s++, o->len++)
        if(o->len + 1 < o->size) o->buf[o->len] = *s;
}

static void putn(out *o, const char *s, size_t n)
{
    for(size_t i = 0; i < n; i++, o->len++)
        if(o->len + 1 < o->size) o->buf[o->len] = s[i];
}

#define KIND_NAME(id, text) text,
static const char *const kind_names[] = {RBF_NODE_LIST(KIND_NAME)};
#undef KIND_NAME

const char *rbf_node_kind_name(rbf_node_kind kind) { return kind < RBF_N_COUNT ? kind_names[kind] : "?"; }

static const char *const op_text[] = {
    "", "^", "*", "/", "\\", "MOD", "+", "-", "=", "<>", "<", ">", "<=", ">=", "AND", "OR", "XOR", "EQV", "IMP",
};

static const struct
{
    uint32_t    flag;
    const char *name;
} flag_names[] = {
    {    RBF_F_PARENS,     ":parens"},
    {    RBF_F_DOTTED,     ":dotted"},
    {       RBF_F_LET,        ":let"},
    {      RBF_F_CALL,       ":call"},
    {      RBF_F_GOTO,       ":goto"},
    {      RBF_F_SEMI,       ":semi"},
    {RBF_F_NOQUESTION, ":noquestion"},
    {    RBF_F_SHARED,     ":shared"},
    {    RBF_F_STATIC,     ":static"},
    {     RBF_F_ARRAY,      ":array"},
    {     RBF_F_BYVAL,      ":byval"},
    {      RBF_F_STEP,       ":step"},
    {       RBF_F_BOX,          ":b"},
    {      RBF_F_FILL,         ":bf"},
    {    RBF_F_SCREEN,     ":screen"},
    {     RBF_F_USING,      ":using"},
    {     RBF_F_QUOTE,      ":quote"},
    {   RBF_F_IMPLIED,    ":implied"},
    {  RBF_F_FRACTION,   ":fraction"},
    {      RBF_F_HASH,       ":hash"},
};

static const char *type_name(uint8_t type)
{
    switch(type)
    {
        case RB_INTEGER:
            return "INTEGER";
        case RB_LONG:
            return "LONG";
        case RB_SINGLE:
            return "SINGLE";
        case RB_DOUBLE:
            return "DOUBLE";
        case RB_STRING:
            return "STRING";
        case RB_FIXED_STRING:
            return "STRING*";
        default:
            return "ANY";
    }
}

static void put_name(out *o, const rbf_names *names, uint32_t name, uint8_t type)
{
    static const char suffix[] = {0, '%', '&', '!', '#', '$'};
    put(o, rbf_names_text(names, name));
    if(type > RB_TYPE_NONE && type <= RB_STRING)
    {
        char s[2] = {suffix[type], 0};
        put(o, s);
    }
}

static void dump(out *o, const rbf_node *n, const rbf_names *names)
{
    char num[48];
    if(!n)
    {
        put(o, "nil");
        return;
    }
    switch(n->kind)
    {
        case RBF_N_SEP:
            put(o, n->op == RBF_P_SEMI ? ";" : ",");
            return;
        case RBF_N_NUM:
        {
            rbf_token t = {.type = n->type, .radix = 10};
            if(n->type == RB_INTEGER || n->type == RB_LONG)
                t.num.i = n->num.i;
            else
                t.num.d = n->num.d;
            rbf_format_number(&t, num);
            put(o, "(num ");
            put(o, num);
            put(o, ")");
            return;
        }
        case RBF_N_STR:
            put(o, "\"");
            putn(o, n->text, n->textlen);
            put(o, "\"");
            return;
        case RBF_N_BINARY:
            put(o, "(");
            put(o, op_text[n->op]);
            put(o, " ");
            dump(o, n->kids[0], names);
            put(o, " ");
            dump(o, n->kids[1], names);
            put(o, ")");
            return;
        case RBF_N_BUILTIN:
            put(o, "(");
            put(o, rbf_keyword_text((rbf_keyword)n->kw));
            if(n->flags & RBF_F_HASH) put(o, " :hash");
            for(uint32_t i = 0; i < n->nkids; i++)
            {
                put(o, " ");
                dump(o, n->kids[i], names);
            }
            put(o, ")");
            return;
        default:
            break;
    }

    put(o, "(");
    put(o, rbf_node_kind_name((rbf_node_kind)n->kind));
    for(size_t i = 0; i < sizeof(flag_names) / sizeof(flag_names[0]); i++)
    {
        if(!(n->flags & flag_names[i].flag)) continue;
        if(flag_names[i].flag == RBF_F_PARENS && (n->kind == RBF_N_VAR || n->kind == RBF_N_FN) && n->nkids) continue;
        put(o, " ");
        put(o, flag_names[i].name);
    }
    if(n->kw)
    {
        put(o, " ");
        put(o, rbf_keyword_text((rbf_keyword)n->kw));
    }
    switch(n->kind)
    {
        case RBF_N_LABEL:
            put(o, " ");
            if(n->flags & RBF_F_NUMBER)
            {
                snprintf(num, sizeof(num), "%ld", (long)n->num.i);
                put(o, num);
            }
            else
                put(o, rbf_names_text(names, n->name));
            break;
        case RBF_N_ASTYPE:
            put(o, " ");
            if(n->type == RB_USER)
                put(o, rbf_names_text(names, n->name));
            else
                put(o, type_name(n->type));
            break;
        case RBF_N_S_DEFTYPE:
            put(o, " ");
            put(o, type_name(n->type));
            put(o, " ");
            for(int c = 0; c < 26; c++)
                if(n->num.i & (1 << c))
                {
                    char letter[2] = {(char)('A' + c), 0};
                    put(o, letter);
                }
            break;
        case RBF_N_S_EVENT:
            put(o, " ");
            put(o, rbf_keyword_text((rbf_keyword)n->num.i));
            break;
        case RBF_N_CASE_VALUE:
            put(o, " ");
            put(o, op_text[n->op]);
            break;
        case RBF_N_S_REM:
        case RBF_N_S_DATA:
            if(n->op) put(o, n->op == RBF_META_STATIC ? " $STATIC" : " $DYNAMIC");
            put(o, " \"");
            putn(o, n->text, n->textlen);
            put(o, "\"");
            break;
        case RBF_N_S_OPEN:
        case RBF_N_S_WIDTH:
            if(n->num.i || n->op)
            {
                snprintf(num, sizeof(num), " =%ld", (long)(n->kind == RBF_N_S_OPEN ? n->num.i : n->op));
                put(o, num);
            }
            break;
        default:
            if(n->name != RBF_NO_NAME)
            {
                put(o, " ");
                put_name(o, names, n->name, n->type);
            }
            break;
    }
    for(uint32_t i = 0; i < n->nkids; i++)
    {
        put(o, " ");
        dump(o, n->kids[i], names);
    }
    put(o, ")");
}

size_t rbf_node_dump(const rbf_node *node, const rbf_names *names, char *buf, size_t size)
{
    out o = {buf, size, 0};
    dump(&o, node, names);
    if(size) buf[o.len < size ? o.len : size - 1] = '\0';
    return o.len;
}

size_t rbf_line_dump(const rbf_line *line, const rbf_names *names, char *buf, size_t size)
{
    out o = {buf, size, 0};
    if(line->error != RBF_MSG_NONE)
    {
        char col[16];
        put(&o, "(error \"");
        put(&o, rbf_msg_text(line->error));
        snprintf(col, sizeof(col), "\" %u)", (unsigned)line->error_col + 1);
        put(&o, col);
    }
    else
        dump(&o, line->body, names);
    if(size) buf[o.len < size ? o.len : size - 1] = '\0';
    return o.len;
}