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
 * @file stmt_io.c
 * @brief Parses the statements of the screen, files, devices, graphics and sound (D320).
 *
 * PRINT takes expressions without separators between them and lists them with a `;`; a token that cannot start an
 * item is "Syntax error". GET and PUT are the graphics forms when a point follows them, and the files' otherwise.
 * LINE's B and BF are names that QBasic lists in capitals; anything else there is "Expected: BF or B or , or
 * end-of-statement".
 */

#include <string.h>

#include "front/internal.h"

/* ---- Helpers ---------------------------------------------------------------------------------------------------- */

/** A file number, with or without its #. */
static rbf_node *file_number(rbf_parser *p, rbf_node *stmt, rbf_msg msg)
{
    if(rbf_accept_punct(p, RBF_P_HASH))
    {
        stmt->flags |= RBF_F_HASH;
        return rbf_parse_expression(p);
    }
    if(!rbf_starts_expression(p)) rbf_fail(p, msg);
    return rbf_parse_expression(p);
}

static rbf_node *expr_list(rbf_parser *p, rbf_node_kind kind, uint32_t start, unsigned n, bool optional)
{
    rbf_node *node = rbf_new(p, kind, start, 0);
    if(optional && rbf_at_eos(p)) return node;
    for(unsigned i = 0; i < n; i++)
    {
        if(i) rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
        rbf_add(p, node, rbf_parse_expression(p));
    }
    return node;
}

/** A point: (x, y) or STEP(x, y). */
static rbf_node *coord(rbf_parser *p, rbf_msg msg)
{
    rbf_node *n = rbf_new(p, RBF_N_COORD, p->pos, 2);
    if(rbf_accept_kw(p, RBF_KW_STEP))
    {
        n->flags |= RBF_F_STEP;
        if(rbf_is_punct(p, RBF_P_LPAREN)) p->tok[p->pos].flags |= RBF_TF_TIGHT;
        msg = RBF_MSG_EXP_LPAREN;
    }
    rbf_expect_punct(p, RBF_P_LPAREN, msg);
    n->kids[0] = rbf_parse_expression(p);
    rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
    n->kids[1] = rbf_parse_expression(p);
    rbf_expect_punct(p, RBF_P_RPAREN, RBF_MSG_EXP_RPAREN);
    return n;
}

static void dash(rbf_parser *p, rbf_msg msg)
{
    if(!rbf_is_punct(p, RBF_P_MINUS)) rbf_fail(p, msg);
    p->tok[p->pos].flags |= RBF_TF_TIGHT;
    p->pos++;
}

/** Optional arguments after a statement's first part: `, [a] [, [b] ...]`, up to @p max of them. */
static void optional_args(rbf_parser *p, rbf_node *n, unsigned max)
{
    for(unsigned i = 0; i < max && rbf_accept_punct(p, RBF_P_COMMA); i++)
    {
        if(rbf_is_punct(p, RBF_P_COMMA) || rbf_at_eos(p))
            rbf_add(p, n, NULL);
        else
            rbf_add(p, n, rbf_parse_expression(p));
    }
}

/* ---- Text --------------------------------------------------------------------------------------------------- */

static rbf_node *parse_print(rbf_parser *p, rbf_node_kind kind, uint32_t start)
{
    rbf_node *n = rbf_new(p, kind, start, 2);
    if(kind == RBF_N_S_PRINT && rbf_accept_punct(p, RBF_P_HASH))
    {
        n->flags |= RBF_F_HASH;
        n->kids[0] = rbf_parse_expression(p);
        rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
    }
    if(rbf_accept_kw(p, RBF_KW_USING))
    {
        n->kids[1] = rbf_parse_expression(p);
        rbf_expect_punct(p, RBF_P_SEMI, RBF_MSG_EXP_SEMI);
    }
    bool     after_item = false;
    uint32_t item_end   = 0;
    while(!rbf_at_eos(p))
    {
        const rbf_token *t = rbf_peek(p);
        if(t->kind == RBF_TK_PUNCT && (t->v == RBF_P_SEMI || t->v == RBF_P_COMMA))
        {
            // With USING, QBasic lists a comma as a semicolon: they do the same there.
            if(n->kids[1]) p->tok[p->pos].v = RBF_P_SEMI;
            rbf_node *sep = rbf_new(p, RBF_N_SEP, p->pos, 0);
            sep->op       = (uint8_t)t->v;
            p->pos++;
            rbf_add(p, n, sep);
            after_item = false;
            continue;
        }
        if(!rbf_starts_expression(p)) rbf_fail(p, RBF_MSG_SYNTAX);
        if(after_item)
        {
            // Items without a separator: QBasic puts a ; between them.
            p->tok[p->pos].flags |= RBF_TF_SEMI;
            rbf_node *sep = rbf_new(p, RBF_N_SEP, p->pos, 0);
            sep->op       = RBF_P_SEMI;
            rbf_add(p, n, sep);
        }
        rbf_add(p, n, rbf_parse_expression(p));
        item_end   = p->pos - 1;
        after_item = true;
    }
    // TAB or SPC last: QBasic puts a ; after it, which keeps the cursor on the line.
    rbf_node *last = n->nkids > 2 ? n->kids[n->nkids - 1] : NULL;
    if(last && last->kind == RBF_N_BUILTIN && (last->kw == RBF_KW_TAB || last->kw == RBF_KW_SPC))
    {
        p->tok[item_end].flags |= RBF_TF_SEMI_AFTER;
        rbf_node *sep = rbf_new(p, RBF_N_SEP, item_end, 0);
        sep->op       = RBF_P_SEMI;
        rbf_add(p, n, sep);
    }
    return n;
}

static rbf_node *parse_write(rbf_parser *p, uint32_t start)
{
    rbf_node *n = rbf_new(p, RBF_N_S_WRITE, start, 1);
    if(rbf_accept_punct(p, RBF_P_HASH))
    {
        n->flags |= RBF_F_HASH;
        n->kids[0] = rbf_parse_expression(p);
        if(rbf_at_eos(p)) return n;
        rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
    }
    if(rbf_at_eos(p)) return n;
    do rbf_add(p, n, rbf_parse_expression(p));
    while(rbf_accept_punct(p, RBF_P_COMMA));
    return n;
}

/** INPUT and LINE INPUT. */
static rbf_node *parse_input(rbf_parser *p, rbf_node_kind kind, uint32_t start)
{
    rbf_node *n = rbf_new(p, kind, start, 2);
    if(rbf_accept_punct(p, RBF_P_HASH))
    {
        n->flags |= RBF_F_HASH;
        n->kids[0] = rbf_parse_expression(p);
        rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
    }
    else
    {
        if(rbf_accept_punct(p, RBF_P_SEMI)) n->flags |= RBF_F_SEMI;
        const rbf_token *t = rbf_peek(p);
        if(t->kind == RBF_TK_STRING)
        {
            n->kids[1] = rbf_parse_expression(p);
            if(kind == RBF_N_S_INPUT && rbf_accept_punct(p, RBF_P_COMMA))
                n->flags |= RBF_F_NOQUESTION;
            else
                rbf_expect_punct(p, RBF_P_SEMI, kind == RBF_N_S_INPUT ? RBF_MSG_EXP_SEMI_COMMA : RBF_MSG_EXP_SEMI);
        }
        else if(t->kind != RBF_TK_NAME)
            rbf_fail(p, (n->flags & RBF_F_SEMI) ? RBF_MSG_EXP_VARIABLE : RBF_MSG_EXP_INPUT_ITEM);
    }
    rbf_add(p, n, rbf_parse_variable(p, RBF_MSG_EXP_VARIABLE));
    if(kind == RBF_N_S_INPUT)
        while(rbf_accept_punct(p, RBF_P_COMMA)) rbf_add(p, n, rbf_parse_variable(p, RBF_MSG_EXP_VARIABLE));
    return n;
}

/* ---- Files ------------------------------------------------------------------------------------------------------ */

/** READ, WRITE or READ WRITE, as RBF_OPEN_READ and RBF_OPEN_WRITE. */
static uint32_t access_mode(rbf_parser *p)
{
    if(rbf_accept_kw(p, RBF_KW_WRITE)) return RBF_OPEN_WRITE;
    rbf_expect_kw(p, RBF_KW_READ, RBF_MSG_EXP_READ_WRITE);
    return rbf_accept_kw(p, RBF_KW_WRITE) ? RBF_OPEN_READ | RBF_OPEN_WRITE : RBF_OPEN_READ;
}

static rbf_node *parse_open(rbf_parser *p, uint32_t start)
{
    rbf_node *first = rbf_parse_expression(p);
    if(rbf_accept_punct(p, RBF_P_COMMA))
    {
        // OPEN mode$, [#]n, name$ [, record length]
        rbf_node *n = rbf_new(p, RBF_N_S_OPEN_OLD, start, 4);
        n->kids[0]  = first;
        n->kids[1]  = file_number(p, n, RBF_MSG_EXP_HASH_EXPRESSION);
        rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
        n->kids[2] = rbf_parse_expression(p);
        if(rbf_accept_punct(p, RBF_P_COMMA)) n->kids[3] = rbf_parse_expression(p);
        return n;
    }
    rbf_node *n = rbf_new(p, RBF_N_S_OPEN, start, 3);
    n->kids[0]  = first;
    rbf_msg msg = RBF_MSG_EXP_OPEN_FOR;
    if(rbf_accept_kw(p, RBF_KW_FOR))
    {
        static const rbf_keyword modes[] = {RBF_KW_APPEND, RBF_KW_INPUT, RBF_KW_OUTPUT, RBF_KW_RANDOM, RBF_KW_BINARY};
        for(size_t i = 0; i < sizeof(modes) / sizeof(modes[0]) && !n->kw; i++)
            if(rbf_accept_kw(p, modes[i])) n->kw = (uint16_t)modes[i];
        if(!n->kw) rbf_fail(p, RBF_MSG_EXP_OPEN_MODE);
        msg = RBF_MSG_EXP_OPEN_ACCESS;
    }
    uint32_t mode = 0;
    if(rbf_accept_kw(p, RBF_KW_ACCESS))
    {
        mode = access_mode(p);
        msg  = mode == RBF_OPEN_READ ? RBF_MSG_EXP_OPEN_WRITE : RBF_MSG_EXP_OPEN_LOCK;
    }
    if(rbf_accept_kw(p, RBF_KW_SHARED))
        mode |= RBF_OPEN_SHARED;
    else if(rbf_accept_kw(p, RBF_KW_LOCK))
        mode |= access_mode(p) << 4;
    n->num.i = (int32_t)mode;
    rbf_expect_kw(p, RBF_KW_AS, msg);
    n->kids[1] = file_number(p, n, RBF_MSG_EXP_HASH_EXPRESSION);
    if(rbf_accept_kw(p, RBF_KW_LEN))
    {
        rbf_expect_punct(p, RBF_P_EQ, RBF_MSG_EXP_EQ);
        n->kids[2] = rbf_parse_expression(p);
    }
    return n;
}

static rbf_node *parse_close(rbf_parser *p, uint32_t start)
{
    rbf_node *n = rbf_new(p, RBF_N_S_CLOSE, start, 0);
    if(rbf_at_eos(p)) return n;
    do rbf_add(p, n, file_number(p, n, RBF_MSG_EXP_HASH_EXPRESSION));
    while(rbf_accept_punct(p, RBF_P_COMMA));
    return n;
}

/** GET and PUT: the graphics form when a point follows, the file form otherwise. */
static rbf_node *parse_get_put(rbf_parser *p, uint32_t start, bool get)
{
    if(rbf_is_punct(p, RBF_P_LPAREN) || rbf_is_kw(p, RBF_KW_STEP))
    {
        rbf_node *n = rbf_new(p, get ? RBF_N_S_GGET : RBF_N_S_GPUT, start, 0);
        rbf_add(p, n, coord(p, RBF_MSG_EXP_STEP_LPAREN));
        if(get)
        {
            dash(p, RBF_MSG_EXP_MINUS);
            rbf_add(p, n, coord(p, RBF_MSG_EXP_STEP_LPAREN));
        }
        rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
        rbf_add(p, n, rbf_parse_variable(p, RBF_MSG_EXP_VARIABLE));
        if(!get && rbf_accept_punct(p, RBF_P_COMMA))
        {
            static const rbf_keyword actions[] = {RBF_KW_AND, RBF_KW_OR, RBF_KW_PRESET, RBF_KW_PSET, RBF_KW_XOR};
            for(size_t i = 0; i < sizeof(actions) / sizeof(actions[0]) && !n->kw; i++)
                if(rbf_accept_kw(p, actions[i])) n->kw = (uint16_t)actions[i];
            if(!n->kw) rbf_fail(p, RBF_MSG_EXP_PUT_ACTION);
        }
        return n;
    }
    rbf_node *n = rbf_new(p, get ? RBF_N_S_GET : RBF_N_S_PUT, start, 3);
    n->kids[0]  = file_number(p, n, RBF_MSG_EXP_HASH_EXPRESSION);
    if(rbf_accept_punct(p, RBF_P_COMMA))
    {
        if(!rbf_is_punct(p, RBF_P_COMMA))
        {
            if(!rbf_starts_expression(p)) rbf_fail(p, RBF_MSG_EXP_EXPRESSION_COMMA);
            n->kids[1] = rbf_parse_expression(p);
        }
        if(rbf_accept_punct(p, RBF_P_COMMA)) n->kids[2] = rbf_parse_variable(p, RBF_MSG_EXP_VARIABLE);
    }
    rbf_expect_eos(p, RBF_MSG_EXP_COMMA_EOS);
    return n;
}

static rbf_node *parse_field(rbf_parser *p, uint32_t start)
{
    rbf_node *n = rbf_new(p, RBF_N_S_FIELD, start, 1);
    n->kids[0]  = file_number(p, n, RBF_MSG_EXP_HASH_EXPRESSION);
    rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
    do
    {
        rbf_node *def = rbf_new(p, RBF_N_FIELDDEF, p->pos, 2);
        def->kids[0]  = rbf_parse_expression(p);
        rbf_expect_kw(p, RBF_KW_AS, RBF_MSG_EXP_AS);
        def->kids[1] = rbf_parse_variable(p, RBF_MSG_EXP_VARIABLE);
        rbf_add(p, n, def);
    } while(rbf_accept_punct(p, RBF_P_COMMA));
    return n;
}

static rbf_node *parse_lock(rbf_parser *p, rbf_node_kind kind, uint32_t start)
{
    rbf_node *n = rbf_new(p, kind, start, 3);
    n->kids[0]  = file_number(p, n, RBF_MSG_EXP_HASH_EXPRESSION);
    if(rbf_accept_punct(p, RBF_P_COMMA))
    {
        if(!rbf_is_kw(p, RBF_KW_TO)) n->kids[1] = rbf_parse_expression(p);
        if(rbf_accept_kw(p, RBF_KW_TO)) n->kids[2] = rbf_parse_expression(p);
    }
    return n;
}

static rbf_node *parse_width(rbf_parser *p, uint32_t start)
{
    rbf_node *n = rbf_new(p, RBF_N_S_WIDTH, start, 0);
    if(rbf_accept_kw(p, RBF_KW_LPRINT))
    {
        n->op = 3;
        rbf_add(p, n, rbf_parse_expression(p));
        return n;
    }
    if(rbf_accept_punct(p, RBF_P_HASH))
    {
        n->op = 1;
        n->flags |= RBF_F_HASH;
        rbf_add(p, n, rbf_parse_expression(p));
        rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
        rbf_add(p, n, rbf_parse_expression(p));
        return n;
    }
    if(rbf_peek(p)->kind == RBF_TK_STRING) n->op = 2;
    rbf_parse_optional_list(p, n, 2);
    return n;
}

/* ---- Graphics --------------------------------------------------------------------------------------------------- */

static rbf_node *parse_line(rbf_parser *p, uint32_t start)
{
    if(rbf_accept_kw(p, RBF_KW_INPUT)) return parse_input(p, RBF_N_S_LINE_INPUT, start);
    rbf_node *n = rbf_new(p, RBF_N_S_LINE, start, 4);
    if(rbf_is_punct(p, RBF_P_LPAREN) || rbf_is_kw(p, RBF_KW_STEP))
    {
        n->kids[0] = coord(p, RBF_MSG_EXP_STEP_LPAREN);
        dash(p, RBF_MSG_EXP_MINUS);
    }
    else
        dash(p, RBF_MSG_EXP_STEP_LPAREN_MINUS);
    n->kids[1] = coord(p, RBF_MSG_EXP_STEP_LPAREN);
    if(!rbf_accept_punct(p, RBF_P_COMMA)) return n;
    if(!rbf_is_punct(p, RBF_P_COMMA) && !rbf_at_eos(p)) n->kids[2] = rbf_parse_expression(p);
    if(!rbf_accept_punct(p, RBF_P_COMMA)) return n;
    rbf_token *t = &p->tok[p->pos];
    if(t->kind == RBF_TK_NAME && t->type == RB_TYPE_NONE)
    {
        const char *box = rbf_names_text(p->names, t->name);
        if((box[0] == 'B' || box[0] == 'b') && box[1] == '\0')
            n->flags |= RBF_F_BOX;
        else if((box[0] == 'B' || box[0] == 'b') && (box[1] == 'F' || box[1] == 'f') && box[2] == '\0')
            n->flags |= RBF_F_FILL;
        else
            rbf_fail(p, RBF_MSG_EXP_LINE_BOX);
        t->flags |= RBF_TF_UPPER;
        p->pos++;
    }
    else if(!rbf_is_punct(p, RBF_P_COMMA) && !rbf_at_eos(p))
        rbf_fail(p, RBF_MSG_EXP_LINE_BOX);
    if(rbf_accept_punct(p, RBF_P_COMMA)) n->kids[3] = rbf_parse_expression(p);
    return n;
}

static rbf_node *parse_view(rbf_parser *p, uint32_t start)
{
    if(rbf_accept_kw(p, RBF_KW_PRINT))
    {
        rbf_node *n = rbf_new(p, RBF_N_S_VIEW_PRINT, start, 0);
        if(rbf_at_eos(p)) return n;
        rbf_add(p, n, rbf_parse_expression(p));
        rbf_expect_kw(p, RBF_KW_TO, RBF_MSG_EXP_TO);
        rbf_add(p, n, rbf_parse_expression(p));
        return n;
    }
    rbf_node *n = rbf_new(p, RBF_N_S_VIEW, start, 0);
    if(rbf_accept_kw(p, RBF_KW_SCREEN)) n->flags |= RBF_F_SCREEN;
    if(!(n->flags & RBF_F_SCREEN) && rbf_at_eos(p)) return n;
    rbf_add(p, n, coord(p, RBF_MSG_EXP_LPAREN));
    dash(p, RBF_MSG_EXP_MINUS);
    rbf_add(p, n, coord(p, RBF_MSG_EXP_LPAREN));
    optional_args(p, n, 2);
    return n;
}

static rbf_node *parse_window(rbf_parser *p, uint32_t start)
{
    rbf_node *n = rbf_new(p, RBF_N_S_WINDOW, start, 0);
    if(rbf_accept_kw(p, RBF_KW_SCREEN)) n->flags |= RBF_F_SCREEN;
    if(!(n->flags & RBF_F_SCREEN) && rbf_at_eos(p)) return n;
    rbf_add(p, n, coord(p, RBF_MSG_EXP_LPAREN));
    dash(p, RBF_MSG_EXP_MINUS);
    rbf_add(p, n, coord(p, RBF_MSG_EXP_LPAREN));
    return n;
}

static rbf_node *parse_palette(rbf_parser *p, uint32_t start)
{
    rbf_node *n = rbf_new(p, RBF_N_S_PALETTE, start, 0);
    if(rbf_accept_kw(p, RBF_KW_USING))
    {
        n->flags |= RBF_F_USING;
        rbf_add(p, n, rbf_parse_variable(p, RBF_MSG_EXP_VARIABLE));
        return n;
    }
    if(rbf_at_eos(p)) return n;
    rbf_add(p, n, rbf_parse_expression(p));
    rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
    rbf_add(p, n, rbf_parse_expression(p));
    return n;
}

static rbf_node *parse_point_stmt(rbf_parser *p, rbf_node_kind kind, uint32_t start, unsigned more)
{
    rbf_node *n = rbf_new(p, kind, start, 0);
    rbf_add(p, n, coord(p, RBF_MSG_EXP_STEP_LPAREN));
    if(kind == RBF_N_S_CIRCLE)
    {
        rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
        rbf_add(p, n, rbf_parse_expression(p));
    }
    optional_args(p, n, more);
    return n;
}

/* ---- Strings, devices and the rest ------------------------------------------------------------------------------ */

static rbf_node *parse_mid(rbf_parser *p, uint32_t start)
{
    rbf_node *n = rbf_new(p, RBF_N_S_MID, start, 4);
    if(!rbf_is_punct(p, RBF_P_LPAREN)) rbf_fail(p, RBF_MSG_EXP_LPAREN);
    p->tok[p->pos].flags |= RBF_TF_TIGHT;
    p->pos++;
    n->kids[0] = rbf_parse_variable(p, RBF_MSG_EXP_VARIABLE);
    rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
    n->kids[1] = rbf_parse_expression(p);
    if(rbf_accept_punct(p, RBF_P_COMMA)) n->kids[2] = rbf_parse_expression(p);
    rbf_expect_punct(p, RBF_P_RPAREN, n->kids[2] ? RBF_MSG_EXP_RPAREN : RBF_MSG_EXP_COMMA_RPAREN);
    rbf_expect_punct(p, RBF_P_EQ, RBF_MSG_EXP_EQ);
    n->kids[3] = rbf_parse_expression(p);
    return n;
}

static rbf_node *assign_builtin(rbf_parser *p, rbf_node_kind kind, uint32_t start)
{
    rbf_node *n = rbf_new(p, kind, start, 1);
    rbf_expect_punct(p, RBF_P_EQ, RBF_MSG_EXP_EQ);
    n->kids[0] = rbf_parse_expression(p);
    return n;
}

static rbf_node *parse_run(rbf_parser *p, uint32_t start)
{
    rbf_node *n = rbf_new(p, RBF_N_S_RUN, start, 0);
    if(rbf_at_eos(p)) return n;
    if(rbf_peek(p)->kind == RBF_TK_NUMBER)
        rbf_add(p, n, rbf_parse_label(p, RBF_MSG_EXP_LABEL));
    else
        rbf_add(p, n, rbf_parse_expression(p));
    return n;
}

rbf_node *rbf_parse_io_statement(rbf_parser *p, rbf_keyword kw)
{
    uint32_t start = p->pos - 1;
    switch(kw)
    {
        case RBF_KW_PRINT:
            return parse_print(p, RBF_N_S_PRINT, start);
        case RBF_KW_LPRINT:
            return parse_print(p, RBF_N_S_LPRINT, start);
        case RBF_KW_WRITE:
            return parse_write(p, start);
        case RBF_KW_INPUT:
            return parse_input(p, RBF_N_S_INPUT, start);
        case RBF_KW_LINE:
            return parse_line(p, start);
        case RBF_KW_OPEN:
            return parse_open(p, start);
        case RBF_KW_CLOSE:
            return parse_close(p, start);
        case RBF_KW_GET:
            return parse_get_put(p, start, true);
        case RBF_KW_PUT:
            return parse_get_put(p, start, false);
        case RBF_KW_FIELD:
            return parse_field(p, start);
        case RBF_KW_SEEK:
        {
            rbf_node *n = rbf_new(p, RBF_N_S_SEEK, start, 0);
            rbf_add(p, n, file_number(p, n, RBF_MSG_EXP_HASH_EXPRESSION));
            rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
            rbf_add(p, n, rbf_parse_expression(p));
            return n;
        }
        case RBF_KW_LOCK:
            return parse_lock(p, RBF_N_S_LOCK, start);
        case RBF_KW_UNLOCK:
            return parse_lock(p, RBF_N_S_UNLOCK, start);
        case RBF_KW_IOCTL:
        {
            rbf_node *n = rbf_new(p, RBF_N_S_IOCTL, start, 0);
            rbf_add(p, n, file_number(p, n, RBF_MSG_EXP_HASH_EXPRESSION));
            rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
            rbf_add(p, n, rbf_parse_expression(p));
            return n;
        }
        case RBF_KW_NAME:
        {
            rbf_node *n = rbf_new(p, RBF_N_S_NAME, start, 2);
            n->kids[0]  = rbf_parse_expression(p);
            rbf_expect_kw(p, RBF_KW_AS, RBF_MSG_EXP_AS);
            n->kids[1] = rbf_parse_expression(p);
            return n;
        }
        case RBF_KW_KILL:
            return expr_list(p, RBF_N_S_KILL, start, 1, false);
        case RBF_KW_FILES:
            return expr_list(p, RBF_N_S_FILES, start, 1, true);
        case RBF_KW_MKDIR:
            return expr_list(p, RBF_N_S_MKDIR, start, 1, false);
        case RBF_KW_CHDIR:
            return expr_list(p, RBF_N_S_CHDIR, start, 1, false);
        case RBF_KW_RMDIR:
            return expr_list(p, RBF_N_S_RMDIR, start, 1, false);
        case RBF_KW_SHELL:
            return expr_list(p, RBF_N_S_SHELL, start, 1, true);
        case RBF_KW_ENVIRON:
            return expr_list(p, RBF_N_S_ENVIRON, start, 1, false);
        case RBF_KW_CHAIN:
            return expr_list(p, RBF_N_S_CHAIN, start, 1, false);
        case RBF_KW_RUN:
            return parse_run(p, start);
        case RBF_KW_PSET:
            return parse_point_stmt(p, RBF_N_S_PSET, start, 1);
        case RBF_KW_PRESET:
            return parse_point_stmt(p, RBF_N_S_PRESET, start, 1);
        case RBF_KW_CIRCLE:
            return parse_point_stmt(p, RBF_N_S_CIRCLE, start, 4);
        case RBF_KW_PAINT:
            return parse_point_stmt(p, RBF_N_S_PAINT, start, 3);
        case RBF_KW_VIEW:
            return parse_view(p, start);
        case RBF_KW_WINDOW:
            return parse_window(p, start);
        case RBF_KW_PALETTE:
            return parse_palette(p, start);
        case RBF_KW_PCOPY:
            return expr_list(p, RBF_N_S_PCOPY, start, 2, false);
        case RBF_KW_SCREEN:
        {
            rbf_node *n = rbf_new(p, RBF_N_S_SCREEN, start, 0);
            rbf_parse_optional_list(p, n, 4);
            return n;
        }
        case RBF_KW_COLOR:
        {
            rbf_node *n = rbf_new(p, RBF_N_S_COLOR, start, 0);
            rbf_parse_optional_list(p, n, 3);
            return n;
        }
        case RBF_KW_LOCATE:
        {
            rbf_node *n = rbf_new(p, RBF_N_S_LOCATE, start, 0);
            rbf_parse_optional_list(p, n, 5);
            return n;
        }
        case RBF_KW_CLS:
            return expr_list(p, RBF_N_S_CLS, start, 1, true);
        case RBF_KW_WIDTH:
            return parse_width(p, start);
        case RBF_KW_BEEP:
            return rbf_new(p, RBF_N_S_BEEP, start, 0);
        case RBF_KW_SOUND:
            return expr_list(p, RBF_N_S_SOUND, start, 2, false);
        case RBF_KW_PLAY:
            if(rbf_is_kw(p, RBF_KW_ON) || rbf_is_kw(p, RBF_KW_OFF) || rbf_is_kw(p, RBF_KW_STOP))
            {
                rbf_node *n = rbf_new(p, RBF_N_S_EVENT, start, 1);
                n->kw       = RBF_KW_PLAY;
                n->num.i    = (int32_t)rbf_peek(p)->v;
                p->pos++;
                return n;
            }
            return expr_list(p, RBF_N_S_PLAY, start, 1, false);
        case RBF_KW_DRAW:
            return expr_list(p, RBF_N_S_DRAW, start, 1, false);
        case RBF_KW_POKE:
            return expr_list(p, RBF_N_S_POKE, start, 2, false);
        case RBF_KW_OUT:
            return expr_list(p, RBF_N_S_OUT, start, 2, false);
        case RBF_KW_WAIT:
        {
            rbf_node *n = expr_list(p, RBF_N_S_WAIT, start, 2, false);
            if(rbf_accept_punct(p, RBF_P_COMMA)) rbf_add(p, n, rbf_parse_expression(p));
            return n;
        }
        case RBF_KW_SLEEP:
            return expr_list(p, RBF_N_S_SLEEP, start, 1, true);
        case RBF_KW_BLOAD:
        {
            rbf_node *n = expr_list(p, RBF_N_S_BLOAD, start, 1, false);
            if(rbf_accept_punct(p, RBF_P_COMMA)) rbf_add(p, n, rbf_parse_expression(p));
            return n;
        }
        case RBF_KW_BSAVE:
            return expr_list(p, RBF_N_S_BSAVE, start, 3, false);
        case RBF_KW_MID_S:
            return parse_mid(p, start);
        case RBF_KW_DATE_S:
            return assign_builtin(p, RBF_N_S_DATE, start);
        case RBF_KW_TIME_S:
            return assign_builtin(p, RBF_N_S_TIME, start);
        default:
            return NULL;
    }
}