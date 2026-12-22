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
 * @file parser.c
 * @brief Parses a line: its line number or label, its statements, control flow, declarations and procedures (D320).
 *
 * A line holds statements separated by colons, maybe after a line number or a label (`name:`), maybe ending with a '
 * comment. Each statement starts with its keyword, or with a name: `name AS type` is a TYPE's element, `name ... =` an
 * assignment, anything else a call without CALL, as QBasic reads them: `x(1)` alone calls x with (1), `x(1, 2)` alone
 * is "Expected: =". A syntax error stops the parse at once with QBasic's message and the column of the token it found.
 */

#include <stdlib.h>
#include <string.h>

#include "front/internal.h"

/** A line number or a label after GOTO and its kin. */
rbf_node *rbf_parse_label(rbf_parser *p, rbf_msg msg)
{
    const rbf_token *t = rbf_peek(p);
    rbf_node        *n = rbf_new(p, RBF_N_LABEL, p->pos, 0);
    if(t->kind == RBF_TK_NUMBER)
    {
        n->flags |= RBF_F_NUMBER;
        if(t->type == RB_INTEGER || t->type == RB_LONG)
            n->num.i = t->num.i;
        else
        {
            n->flags |= RBF_F_FRACTION;
            n->num.i = (int32_t)t->num.d;
        }
    }
    else if(t->kind == RBF_TK_NAME && t->type == RB_TYPE_NONE)
        n->name = t->name;
    else
        rbf_fail(p, msg);
    p->pos++;
    return n;
}

/** Up to @p max expressions separated by commas, any of them left out: COLOR 1, , 2. */
void rbf_parse_optional_list(rbf_parser *p, rbf_node *n, unsigned max)
{
    for(unsigned i = 0; i < max; i++)
    {
        if(rbf_is_punct(p, RBF_P_COMMA) || rbf_at_eos(p))
            rbf_add(p, n, NULL);
        else
            rbf_add(p, n, rbf_parse_expression(p));
        if(i + 1 == max || !rbf_accept_punct(p, RBF_P_COMMA)) break;
        // A comma needs something after it: SCREEN 13,, is an error.
        if(rbf_at_eos(p)) rbf_fail(p, RBF_MSG_EXP_EXPRESSION);
    }
    while(n->nkids && !n->kids[n->nkids - 1]) n->nkids--;
}

static rbf_node *simple(rbf_parser *p, rbf_node_kind kind, uint32_t start, unsigned nexpr)
{
    rbf_node *n = rbf_new(p, kind, start, 0);
    for(unsigned i = 0; i < nexpr; i++)
    {
        if(i) rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
        rbf_add(p, n, rbf_parse_expression(p));
    }
    return n;
}

/* ---- Declarations ----------------------------------------------------------------------------------------------- */

/** AS type: INTEGER, LONG, SINGLE, DOUBLE, STRING (* n if @p fixed), a TYPE's name, or ANY if @p any. */
rbf_node *rbf_parse_astype(rbf_parser *p, bool any, bool fixed)
{
    const rbf_token *t = rbf_peek(p);
    rbf_node        *n = rbf_new(p, RBF_N_ASTYPE, p->pos, 0);
    if(t->kind == RBF_TK_NAME && t->type == RB_TYPE_NONE)
    {
        n->type = RB_USER;
        n->name = t->name;
    }
    else if(t->kind == RBF_TK_KEYWORD)
        switch(t->v)
        {
            case RBF_KW_INTEGER:
                n->type = RB_INTEGER;
                break;
            case RBF_KW_LONG:
                n->type = RB_LONG;
                break;
            case RBF_KW_SINGLE:
                n->type = RB_SINGLE;
                break;
            case RBF_KW_DOUBLE:
                n->type = RB_DOUBLE;
                break;
            case RBF_KW_STRING:
                n->type = RB_STRING;
                break;
            case RBF_KW_ANY:
                if(!any) rbf_fail(p, RBF_MSG_EXP_TYPE);
                n->type = RB_TYPE_NONE;
                break;
            default:
                rbf_fail(p, any ? RBF_MSG_EXP_TYPE_ANY : RBF_MSG_EXP_TYPE);
        }
    else
        rbf_fail(p, any ? RBF_MSG_EXP_TYPE_ANY : RBF_MSG_EXP_TYPE);
    p->pos++;
    if(n->type == RB_STRING && fixed && rbf_accept_punct(p, RBF_P_MUL))
    {
        const rbf_token *len = rbf_peek(p);
        rbf_node        *k;
        if(len->kind == RBF_TK_NUMBER)
            k = rbf_parse_expression(p);
        else if(len->kind == RBF_TK_NAME)
        {
            k       = rbf_new(p, RBF_N_VAR, p->pos, 0);
            k->name = len->name;
            k->type = len->type;
            p->pos++;
        }
        else
            rbf_fail(p, RBF_MSG_SYNTAX);
        n->type = RB_FIXED_STRING;
        rbf_add(p, n, k);
    }
    return n;
}

/** A name in DIM, REDIM, STATIC, SHARED or COMMON, with its bounds and its type. */
static rbf_node *parse_decl(rbf_parser *p, rbf_msg msg)
{
    const rbf_token *t = rbf_peek(p);
    if(t->kind != RBF_TK_NAME) rbf_fail(p, msg);
    rbf_node *n = rbf_new(p, RBF_N_DECL, p->pos, 0);
    n->name     = t->name;
    n->type     = t->type;
    p->pos++;
    rbf_add(p, n, NULL);
    if(rbf_accept_punct(p, RBF_P_LPAREN))
    {
        n->flags |= RBF_F_PARENS;
        if(!rbf_accept_punct(p, RBF_P_RPAREN))
        {
            do
            {
                rbf_node *b = rbf_new(p, RBF_N_BOUND, p->pos, 2);
                b->kids[1]  = rbf_parse_expression(p);
                if(rbf_accept_kw(p, RBF_KW_TO))
                {
                    b->kids[0] = b->kids[1];
                    b->kids[1] = rbf_parse_expression(p);
                }
                rbf_add(p, n, b);
            } while(rbf_accept_punct(p, RBF_P_COMMA));
            rbf_expect_punct(p, RBF_P_RPAREN, RBF_MSG_EXP_RPAREN);
        }
    }
    if(rbf_accept_kw(p, RBF_KW_AS)) n->kids[0] = rbf_parse_astype(p, false, true);
    return n;
}

static rbf_node *parse_decls(rbf_parser *p, rbf_node_kind kind, uint32_t start, rbf_msg first)
{
    rbf_node *n = rbf_new(p, kind, start, 0);
    if((kind == RBF_N_S_DIM || kind == RBF_N_S_REDIM || kind == RBF_N_S_COMMON) && rbf_accept_kw(p, RBF_KW_SHARED))
        n->flags |= RBF_F_SHARED;
    rbf_add(p, n, parse_decl(p, (n->flags & RBF_F_SHARED) ? RBF_MSG_EXP_VARIABLE : first));
    while(rbf_accept_punct(p, RBF_P_COMMA)) rbf_add(p, n, parse_decl(p, RBF_MSG_EXP_VARIABLE));
    rbf_expect_eos(p, RBF_MSG_EXP_COMMA_EOS);
    return n;
}

/** A procedure's parameters, the ( being the next token. */
static void parse_params(rbf_parser *p, rbf_node *n, bool declare, bool deffn)
{
    p->tok[p->pos].flags |= RBF_TF_SPACE;
    p->pos++;
    n->flags |= RBF_F_PARENS;
    if(rbf_accept_punct(p, RBF_P_RPAREN)) return;
    do
    {
        rbf_node *param = rbf_new(p, RBF_N_PARAM, p->pos, 1);
        if(!deffn && rbf_accept_kw(p, RBF_KW_BYVAL)) param->flags |= RBF_F_BYVAL;
        const rbf_token *t = rbf_peek(p);
        if(t->kind != RBF_TK_NAME)
            rbf_fail(p, (param->flags & RBF_F_BYVAL) ? RBF_MSG_EXP_IDENT
                        : n->nkids == 0 && !deffn    ? RBF_MSG_EXP_VARIABLE_RPAREN
                                                     : RBF_MSG_EXP_VARIABLE);
        param->name = t->name;
        param->type = t->type;
        p->pos++;
        if(!deffn && rbf_accept_punct(p, RBF_P_LPAREN))
        {
            rbf_expect_punct(p, RBF_P_RPAREN, RBF_MSG_EXP_RPAREN);
            param->flags |= RBF_F_ARRAY;
        }
        if(rbf_accept_kw(p, RBF_KW_AS)) param->kids[0] = rbf_parse_astype(p, declare, false);
        rbf_add(p, n, param);
    } while(rbf_accept_punct(p, RBF_P_COMMA));
    rbf_expect_punct(p, RBF_P_RPAREN, RBF_MSG_EXP_COMMA_RPAREN);
}

/** SUB, FUNCTION and DECLARE's headers. */
static rbf_node *parse_proc(rbf_parser *p, rbf_node_kind kind, uint32_t start, rbf_keyword which)
{
    const rbf_token *t = rbf_peek(p);
    if(t->kind != RBF_TK_NAME && t->kind != RBF_TK_FNNAME) rbf_fail(p, RBF_MSG_EXP_IDENT);
    rbf_node *n = rbf_new(p, kind, start, 0);
    n->name     = t->name;
    n->type     = t->type;
    if(kind == RBF_N_S_DECLARE) n->kw = (uint16_t)which;
    p->pos++;
    if(rbf_is_punct(p, RBF_P_LPAREN)) parse_params(p, n, kind == RBF_N_S_DECLARE, false);
    if(kind != RBF_N_S_DECLARE)
    {
        if(rbf_accept_kw(p, RBF_KW_STATIC)) n->flags |= RBF_F_STATIC;
        rbf_expect_eos(p, (n->flags & (RBF_F_PARENS | RBF_F_STATIC)) ? RBF_MSG_EXP_STATIC_EOS : RBF_MSG_EXP_LPAREN_EOS);
    }
    return n;
}

static rbf_node *parse_def(rbf_parser *p, uint32_t start)
{
    if(rbf_accept_kw(p, RBF_KW_SEG))
    {
        rbf_node *n = rbf_new(p, RBF_N_S_DEF_SEG, start, 0);
        if(rbf_accept_punct(p, RBF_P_EQ)) rbf_add(p, n, rbf_parse_expression(p));
        return n;
    }
    const rbf_token *t = rbf_peek(p);
    if(t->kind != RBF_TK_FNNAME) rbf_fail(p, RBF_MSG_EXP_FN);
    rbf_node *n = rbf_new(p, RBF_N_S_DEF_FN, start, 0);
    n->name     = t->name;
    n->type     = t->type;
    p->pos++;
    rbf_add(p, n, NULL);
    if(rbf_is_punct(p, RBF_P_LPAREN)) parse_params(p, n, false, true);
    if(rbf_accept_punct(p, RBF_P_EQ)) n->kids[0] = rbf_parse_expression(p);
    return n;
}

static rbf_node *parse_deftype(rbf_parser *p, uint32_t start, rb_type type)
{
    rbf_node *n = rbf_new(p, RBF_N_S_DEFTYPE, start, 0);
    n->type     = (uint8_t)type;
    do
    {
        char first = 0, last = 0;
        for(int k = 0; k < 2; k++)
        {
            rbf_token  *t    = &p->tok[p->pos];
            const char *text = t->kind == RBF_TK_NAME ? rbf_names_text(p->names, t->name) : "";
            if(t->kind != RBF_TK_NAME || t->type != RB_TYPE_NONE || strlen(text) != 1) rbf_fail(p, RBF_MSG_EXP_LETTER);
            t->flags |= RBF_TF_UPPER;
            last = (char)(text[0] & ~0x20);
            if(k == 0) first = last;
            p->pos++;
            if(k == 1 || !rbf_is_punct(p, RBF_P_MINUS)) break;
            p->tok[p->pos].flags |= RBF_TF_NOSPACE | RBF_TF_UNARY;
            p->pos++;
            p->tok[p->pos].flags |= RBF_TF_NOSPACE;
        }
        if(last < first) rbf_fail(p, RBF_MSG_EXP_LETTER);
        for(char c = first; c <= last; c++) n->num.i |= (int32_t)(1u << (c - 'A'));
    } while(rbf_accept_punct(p, RBF_P_COMMA));
    return n;
}

static rbf_node *parse_end(rbf_parser *p, uint32_t start)
{
    static const struct
    {
        rbf_keyword   kw;
        rbf_node_kind kind;
    } ends[] = {
        {      RBF_KW_IF,       RBF_N_S_END_IF},
        {  RBF_KW_SELECT,   RBF_N_S_END_SELECT},
        {     RBF_KW_SUB,      RBF_N_S_END_SUB},
        {     RBF_KW_DEF,      RBF_N_S_END_DEF},
        {RBF_KW_FUNCTION, RBF_N_S_END_FUNCTION},
        {    RBF_KW_TYPE,     RBF_N_S_END_TYPE},
    };

    for(size_t i = 0; i < sizeof(ends) / sizeof(ends[0]); i++)
        if(rbf_accept_kw(p, ends[i].kw)) return rbf_new(p, ends[i].kind, start, 0);
    rbf_expect_eos(p, RBF_MSG_EXP_END);
    return rbf_new(p, RBF_N_S_END, start, 0);
}

/* ---- Control flow ----------------------------------------------------------------------------------------------- */

/** The statements of an IF in one line, after THEN or ELSE: a line number alone, or statements to ELSE or the end. */
static rbf_node *parse_if_part(rbf_parser *p)
{
    uint32_t  start = p->pos;
    rbf_node *block = rbf_new(p, RBF_N_BLOCK, start, 0);
    if(rbf_peek(p)->kind == RBF_TK_NUMBER)
    {
        rbf_node *go = rbf_new(p, RBF_N_S_GOTO, start, 1);
        go->flags |= RBF_F_IMPLIED;
        go->kids[0] = rbf_parse_label(p, RBF_MSG_EXP_LABEL);
        rbf_add(p, block, go);
        return block;
    }
    p->if_depth++;
    while(true)
    {
        rbf_add(p, block, rbf_parse_statement(p));
        if(rbf_peek(p)->kind == RBF_TK_QUOTE)
        {
            rbf_node *rem = rbf_new(p, RBF_N_S_REM, p->pos, 0);
            rem->flags |= RBF_F_QUOTE;
            rem->text    = p->line->pool + rbf_peek(p)->text;
            rem->textlen = rbf_peek(p)->textlen;
            p->pos++;
            rbf_add(p, block, rem);
        }
        if(!rbf_is_punct(p, RBF_P_COLON)) break;
        p->pos++;
        p->tok[p->pos].flags |= RBF_TF_STMT;
    }
    p->if_depth--;
    return block;
}

static rbf_node *parse_if(rbf_parser *p, uint32_t start)
{
    rbf_node *cond = rbf_parse_expression(p);
    rbf_node *n;
    if(rbf_accept_kw(p, RBF_KW_THEN))
    {
        const rbf_token *t = rbf_peek(p);
        if(t->kind == RBF_TK_END || t->kind == RBF_TK_QUOTE)
        {
            n          = rbf_new(p, RBF_N_S_IF_BLOCK, start, 1);
            n->kids[0] = cond;
            return n;
        }
        n          = rbf_new(p, RBF_N_S_IF, start, 3);
        n->kids[0] = cond;
        n->kids[1] = parse_if_part(p);
    }
    else if(rbf_accept_kw(p, RBF_KW_GOTO))
    {
        n = rbf_new(p, RBF_N_S_IF, start, 3);
        n->flags |= RBF_F_GOTO;
        n->kids[0]   = cond;
        n->kids[1]   = rbf_new(p, RBF_N_BLOCK, p->pos, 0);
        rbf_node *go = rbf_new(p, RBF_N_S_GOTO, p->pos, 1);
        go->kids[0]  = rbf_parse_label(p, RBF_MSG_EXP_LABEL);
        rbf_add(p, n->kids[1], go);
    }
    else
        rbf_fail(p, RBF_MSG_EXP_THEN);
    if(rbf_is_kw(p, RBF_KW_ELSE))
    {
        p->tok[p->pos].flags |= RBF_TF_ELSE1;
        p->pos++;
        n->kids[2] = parse_if_part(p);
    }
    return n;
}

static rbf_node *parse_case(rbf_parser *p, uint32_t start)
{
    if(rbf_accept_kw(p, RBF_KW_ELSE)) return rbf_new(p, RBF_N_S_CASE_ELSE, start, 0);
    rbf_node *n = rbf_new(p, RBF_N_S_CASE, start, 0);
    do
    {
        uint32_t  at = p->pos;
        rbf_node *item;
        if(rbf_accept_kw(p, RBF_KW_IS))
        {
            rbf_op op = rbf_relation(rbf_peek(p));
            if(op == RBF_OP_NONE) rbf_fail(p, RBF_MSG_EXP_RELOP);
            p->pos++;
            item          = rbf_new(p, RBF_N_CASE_VALUE, at, 1);
            item->op      = (uint8_t)op;
            item->kids[0] = rbf_parse_expression(p);
        }
        else if(rbf_relation(rbf_peek(p)) != RBF_OP_NONE)
        {
            item     = rbf_new(p, RBF_N_CASE_VALUE, at, 1);
            item->op = (uint8_t)rbf_relation(rbf_peek(p));
            p->tok[p->pos].flags |= RBF_TF_IS;
            p->pos++;
            item->kids[0] = rbf_parse_expression(p);
        }
        else
        {
            if(!rbf_starts_expression(p)) rbf_fail(p, n->nkids ? RBF_MSG_EXP_EXPRESSION : RBF_MSG_EXP_CASE_ITEM);
            rbf_node *value = rbf_parse_expression(p);
            if(rbf_accept_kw(p, RBF_KW_TO))
            {
                item          = rbf_new(p, RBF_N_CASE_RANGE, at, 2);
                item->kids[0] = value;
                item->kids[1] = rbf_parse_expression(p);
            }
            else
            {
                item          = rbf_new(p, RBF_N_CASE_VALUE, at, 1);
                item->op      = RBF_OP_EQ;
                item->kids[0] = value;
                if(!rbf_is_punct(p, RBF_P_COMMA)) rbf_expect_eos(p, RBF_MSG_EXP_TO_EOS);
            }
        }
        rbf_add(p, n, item);
    } while(rbf_accept_punct(p, RBF_P_COMMA));
    rbf_expect_eos(p, RBF_MSG_EXP_COMMA_EOS);
    return n;
}

static rbf_node *parse_loop_cond(rbf_parser *p, rbf_node_kind kind, uint32_t start)
{
    rbf_node *n = rbf_new(p, kind, start, 0);
    if(rbf_accept_kw(p, RBF_KW_WHILE))
        n->kw = RBF_KW_WHILE;
    else if(rbf_accept_kw(p, RBF_KW_UNTIL))
        n->kw = RBF_KW_UNTIL;
    else
    {
        rbf_expect_eos(p, RBF_MSG_EXP_WHILE_UNTIL_EOS);
        return n;
    }
    rbf_add(p, n, rbf_parse_expression(p));
    return n;
}

static rbf_node *parse_for(rbf_parser *p, uint32_t start)
{
    rbf_node *n = rbf_new(p, RBF_N_S_FOR, start, 4);
    n->kids[0]  = rbf_parse_variable(p, RBF_MSG_EXP_VARIABLE);
    rbf_expect_punct(p, RBF_P_EQ, RBF_MSG_EXP_EQ);
    n->kids[1] = rbf_parse_expression(p);
    rbf_expect_kw(p, RBF_KW_TO, RBF_MSG_EXP_TO);
    n->kids[2] = rbf_parse_expression(p);
    if(rbf_accept_kw(p, RBF_KW_STEP)) n->kids[3] = rbf_parse_expression(p);
    rbf_expect_eos(p, n->kids[3] ? RBF_MSG_EXP_EOS : RBF_MSG_EXP_STEP_EOS);
    return n;
}

static rbf_node *parse_next(rbf_parser *p, uint32_t start)
{
    rbf_node *n = rbf_new(p, RBF_N_S_NEXT, start, 0);
    if(rbf_at_eos(p)) return n;
    rbf_add(p, n, rbf_parse_variable(p, RBF_MSG_EXP_VARIABLE_EOS));
    while(rbf_accept_punct(p, RBF_P_COMMA)) rbf_add(p, n, rbf_parse_variable(p, RBF_MSG_EXP_VARIABLE));
    rbf_expect_eos(p, RBF_MSG_EXP_COMMA_EOS);
    return n;
}

static rbf_node *parse_exit(rbf_parser *p, uint32_t start)
{
    static const rbf_keyword blocks[] = {RBF_KW_DEF, RBF_KW_DO, RBF_KW_FOR, RBF_KW_FUNCTION, RBF_KW_SUB};
    for(size_t i = 0; i < sizeof(blocks) / sizeof(blocks[0]); i++)
        if(rbf_accept_kw(p, blocks[i]))
        {
            rbf_node *n = rbf_new(p, RBF_N_S_EXIT, start, 0);
            n->kw       = (uint16_t)blocks[i];
            // In the main module, where only a DEF FN can be left, QBasic lists EXIT SUB and EXIT FUNCTION as EXIT DEF.
            if(!(p->ctx & RBF_CTX_PROC) && (n->kw == RBF_KW_SUB || n->kw == RBF_KW_FUNCTION))
            {
                n->kw                = RBF_KW_DEF;
                p->tok[p->pos - 1].v = RBF_KW_DEF;
            }
            return n;
        }
    rbf_fail(p, RBF_MSG_EXP_EXIT);
}

/** The keywords that are events: ON event GOSUB, and event ON, OFF or STOP. */
static bool is_event(rbf_keyword kw)
{
    return kw == RBF_KW_COM || kw == RBF_KW_KEY || kw == RBF_KW_PEN || kw == RBF_KW_PLAY || kw == RBF_KW_STRIG ||
           kw == RBF_KW_TIMER || kw == RBF_KW_UEVENT;
}

/** An event's argument in parentheses, if it takes one; the event's keyword is the previous token. */
static rbf_node *parse_event_arg(rbf_parser *p, rbf_keyword kw)
{
    if(kw == RBF_KW_PEN || kw == RBF_KW_UEVENT) return NULL;
    if(!rbf_is_punct(p, RBF_P_LPAREN)) rbf_fail(p, RBF_MSG_EXP_LPAREN);
    p->tok[p->pos].flags |= RBF_TF_TIGHT;
    p->pos++;
    rbf_node *arg = rbf_parse_expression(p);
    rbf_expect_punct(p, RBF_P_RPAREN, RBF_MSG_EXP_RPAREN);
    return arg;
}

static rbf_node *parse_event(rbf_parser *p, uint32_t start, rbf_keyword kw, bool arg)
{
    rbf_node *n = rbf_new(p, RBF_N_S_EVENT, start, 1);
    n->kw       = (uint16_t)kw;
    if(arg) n->kids[0] = parse_event_arg(p, kw);
    if(rbf_accept_kw(p, RBF_KW_ON))
        n->num.i = RBF_KW_ON;
    else if(rbf_accept_kw(p, RBF_KW_OFF))
        n->num.i = RBF_KW_OFF;
    else if(rbf_accept_kw(p, RBF_KW_STOP))
        n->num.i = RBF_KW_STOP;
    else
        rbf_fail(p, RBF_MSG_EXP_ON_OFF_STOP);
    return n;
}

static rbf_node *parse_on(rbf_parser *p, uint32_t start)
{
    if(rbf_accept_kw(p, RBF_KW_ERROR))
    {
        rbf_expect_kw(p, RBF_KW_GOTO, RBF_MSG_EXP_GOTO);
        rbf_node *n = rbf_new(p, RBF_N_S_ON_ERROR, start, 1);
        n->kids[0]  = rbf_parse_label(p, RBF_MSG_EXP_LABEL);
        return n;
    }
    const rbf_token *t = rbf_peek(p);
    if(t->kind == RBF_TK_KEYWORD && is_event((rbf_keyword)t->v))
    {
        rbf_keyword kw = (rbf_keyword)t->v;
        p->pos++;
        rbf_node *n = rbf_new(p, RBF_N_S_ON_EVENT, start, 2);
        n->kw       = (uint16_t)kw;
        n->kids[0]  = parse_event_arg(p, kw);
        rbf_expect_kw(p, RBF_KW_GOSUB, RBF_MSG_EXP_GOSUB);
        n->kids[1] = rbf_parse_label(p, RBF_MSG_EXP_LABEL);
        return n;
    }
    rbf_node *expr = rbf_parse_expression(p);
    rbf_node *n;
    if(rbf_accept_kw(p, RBF_KW_GOTO))
        n = rbf_new(p, RBF_N_S_ON_GOTO, start, 0);
    else if(rbf_accept_kw(p, RBF_KW_GOSUB))
        n = rbf_new(p, RBF_N_S_ON_GOSUB, start, 0);
    else
        rbf_fail(p, RBF_MSG_EXP_GOTO_GOSUB);
    rbf_add(p, n, expr);
    do rbf_add(p, n, rbf_parse_label(p, RBF_MSG_EXP_LABEL));
    while(rbf_accept_punct(p, RBF_P_COMMA));
    return n;
}

static rbf_node *parse_key(rbf_parser *p, uint32_t start)
{
    if(rbf_is_punct(p, RBF_P_LPAREN)) return parse_event(p, start, RBF_KW_KEY, true);
    rbf_node *n = rbf_new(p, RBF_N_S_KEY, start, 0);
    if(rbf_accept_kw(p, RBF_KW_ON))
        n->kw = RBF_KW_ON;
    else if(rbf_accept_kw(p, RBF_KW_OFF))
        n->kw = RBF_KW_OFF;
    else if(rbf_accept_kw(p, RBF_KW_LIST))
        n->kw = RBF_KW_LIST;
    else
    {
        if(!rbf_starts_expression(p)) rbf_fail(p, RBF_MSG_EXP_KEY);
        rbf_add(p, n, rbf_parse_expression(p));
        rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
        rbf_add(p, n, rbf_parse_expression(p));
    }
    return n;
}

static rbf_node *parse_resume(rbf_parser *p, uint32_t start)
{
    rbf_node *n = rbf_new(p, RBF_N_S_RESUME, start, 0);
    if(rbf_accept_kw(p, RBF_KW_NEXT))
        n->kw = RBF_KW_NEXT;
    else if(!rbf_at_eos(p))
        rbf_add(p, n, rbf_parse_label(p, RBF_MSG_EXP_RESUME));
    return n;
}

static rbf_node *optional_label(rbf_parser *p, rbf_node_kind kind, uint32_t start)
{
    rbf_node *n = rbf_new(p, kind, start, 0);
    if(!rbf_at_eos(p)) rbf_add(p, n, rbf_parse_label(p, RBF_MSG_EXP_LABEL));
    return n;
}

/* ---- Assignments and calls -------------------------------------------------------------------------------------- */

static rbf_node *parse_let(rbf_parser *p, uint32_t start, bool explicit_let)
{
    const rbf_token *t = rbf_peek(p);
    if(t->kind != RBF_TK_NAME && t->kind != RBF_TK_FNNAME)
        rbf_fail(p, explicit_let ? RBF_MSG_EXP_LET : RBF_MSG_EXP_STATEMENT);
    rbf_node *n = rbf_new(p, RBF_N_S_LET, start, 2);
    if(explicit_let) n->flags |= RBF_F_LET;
    n->kids[0] = rbf_parse_name_ref(p);
    rbf_expect_punct(p, RBF_P_EQ, RBF_MSG_EXP_EQ);
    n->kids[1] = rbf_parse_expression(p);
    return n;
}

/** A statement that starts with a name: a TYPE's element, an assignment, or a call without CALL. */
static rbf_node *parse_name_statement(rbf_parser *p)
{
    uint32_t         start = p->pos;
    const rbf_token *t     = rbf_peek(p);
    if(t->kind == RBF_TK_NAME && rbf_peek_at(p, 1)->kind == RBF_TK_KEYWORD && rbf_peek_at(p, 1)->v == RBF_KW_AS)
    {
        rbf_node *n = rbf_new(p, RBF_N_S_ELEMENT, start, 1);
        n->name     = t->name;
        n->type     = t->type;
        p->pos += 2;
        n->kids[0] = rbf_parse_astype(p, false, true);
        return n;
    }
    if(t->kind == RBF_TK_FNNAME) return parse_let(p, start, false);

    rbf_node *target = rbf_parse_name_ref(p);
    if(rbf_is_punct(p, RBF_P_EQ))
    {
        p->pos++;
        rbf_node *n = rbf_new(p, RBF_N_S_LET, start, 2);
        n->kids[0]  = target;
        n->kids[1]  = rbf_parse_expression(p);
        return n;
    }
    // Not an assignment: a call, whose first argument may be in parentheses, `x (1)`, but not `x(1, 2)`.
    if(target->kind != RBF_N_VAR || ((target->flags & RBF_F_PARENS) && target->nkids != 1)) rbf_fail(p, RBF_MSG_EXP_EQ);
    p->pos      = start + 1;
    rbf_node *n = rbf_new(p, RBF_N_S_CALL, start, 0);
    n->name     = t->name;
    n->type     = t->type;
    if(!rbf_at_eos(p))
    {
        if(rbf_is_punct(p, RBF_P_LPAREN)) p->tok[p->pos].flags |= RBF_TF_SPACE;
        do rbf_add(p, n, rbf_parse_expression(p));
        while(rbf_accept_punct(p, RBF_P_COMMA));
    }
    return n;
}

static rbf_node *parse_call(rbf_parser *p, uint32_t start)
{
    const rbf_token *t = rbf_peek(p);
    if(t->kind != RBF_TK_NAME) rbf_fail(p, RBF_MSG_EXP_IDENT);
    rbf_node *n = rbf_new(p, RBF_N_S_CALL, start, 0);
    n->flags |= RBF_F_CALL;
    n->name = t->name;
    n->type = t->type;
    p->pos++;
    if(rbf_accept_punct(p, RBF_P_LPAREN) && !rbf_accept_punct(p, RBF_P_RPAREN))
    {
        do rbf_add(p, n, rbf_parse_expression(p));
        while(rbf_accept_punct(p, RBF_P_COMMA));
        rbf_expect_punct(p, RBF_P_RPAREN, RBF_MSG_EXP_COMMA_RPAREN);
    }
    return n;
}

/* ---- Statements ------------------------------------------------------------------------------------------------- */

static rbf_node *comment(rbf_parser *p, uint32_t start, const rbf_token *text, bool quote)
{
    rbf_node *n = rbf_new(p, RBF_N_S_REM, start, 0);
    if(quote) n->flags |= RBF_F_QUOTE;
    n->text       = p->line->pool + text->text;
    n->textlen    = text->textlen;
    // A metacommand: $STATIC or $DYNAMIC first in the comment, which the lexer put in capitals.
    const char *s = n->text;
    uint32_t    i = 0;
    while(i < n->textlen && (s[i] == ' ' || s[i] == '\t')) i++;
    if(n->textlen - i >= 7 && strncmp(s + i, "$STATIC", 7) == 0)
        n->op = RBF_META_STATIC;
    else if(n->textlen - i >= 8 && strncmp(s + i, "$DYNAMIC", 8) == 0)
        n->op = RBF_META_DYNAMIC;
    return n;
}

static rbf_node *parse_keyword_statement(rbf_parser *p, rbf_keyword kw, uint32_t start)
{
    switch(kw)
    {
        case RBF_KW_REM:
        {
            const rbf_token *text = rbf_peek(p);
            p->pos++;
            return comment(p, start, text, false);
        }
        case RBF_KW_DATA:
        {
            const rbf_token *text = rbf_peek(p);
            rbf_node        *n    = rbf_new(p, RBF_N_S_DATA, start, 0);
            n->text               = p->line->pool + text->text;
            n->textlen            = text->textlen;
            p->pos++;
            return n;
        }
        case RBF_KW_LET:
            return parse_let(p, start, true);
        case RBF_KW_CALL:
            return parse_call(p, start);
        case RBF_KW_IF:
            return parse_if(p, start);
        case RBF_KW_ELSEIF:
        {
            rbf_node *n = rbf_new(p, RBF_N_S_ELSEIF, start, 1);
            n->kids[0]  = rbf_parse_expression(p);
            rbf_expect_kw(p, RBF_KW_THEN, RBF_MSG_EXP_THEN);
            return n;
        }
        case RBF_KW_ELSE:
            return rbf_new(p, RBF_N_S_ELSE, start, 0);
        case RBF_KW_SELECT:
        {
            rbf_expect_kw(p, RBF_KW_CASE, RBF_MSG_EXP_CASE);
            rbf_node *n = rbf_new(p, RBF_N_S_SELECT, start, 1);
            n->kids[0]  = rbf_parse_expression(p);
            return n;
        }
        case RBF_KW_CASE:
            return parse_case(p, start);
        case RBF_KW_END:
            return parse_end(p, start);
        case RBF_KW_FOR:
            return parse_for(p, start);
        case RBF_KW_NEXT:
            return parse_next(p, start);
        case RBF_KW_DO:
            return parse_loop_cond(p, RBF_N_S_DO, start);
        case RBF_KW_LOOP:
            return parse_loop_cond(p, RBF_N_S_LOOP, start);
        case RBF_KW_WHILE:
            return simple(p, RBF_N_S_WHILE, start, 1);
        case RBF_KW_WEND:
            return rbf_new(p, RBF_N_S_WEND, start, 0);
        case RBF_KW_EXIT:
            return parse_exit(p, start);
        case RBF_KW_GOTO:
        case RBF_KW_GOSUB:
        {
            rbf_node *n = rbf_new(p, kw == RBF_KW_GOTO ? RBF_N_S_GOTO : RBF_N_S_GOSUB, start, 1);
            n->kids[0]  = rbf_parse_label(p, RBF_MSG_EXP_LABEL);
            return n;
        }
        case RBF_KW_RETURN:
            return optional_label(p, RBF_N_S_RETURN, start);
        case RBF_KW_RESTORE:
            return optional_label(p, RBF_N_S_RESTORE, start);
        case RBF_KW_RESUME:
            return parse_resume(p, start);
        case RBF_KW_ON:
            return parse_on(p, start);
        case RBF_KW_COM:
        case RBF_KW_STRIG:
            if(kw == RBF_KW_STRIG && !rbf_is_punct(p, RBF_P_LPAREN)) return parse_event(p, start, kw, false);
            return parse_event(p, start, kw, true);
        case RBF_KW_TIMER:
        case RBF_KW_PEN:
        case RBF_KW_UEVENT:
            return parse_event(p, start, kw, false);
        case RBF_KW_KEY:
            return parse_key(p, start);
        case RBF_KW_ERROR:
            return simple(p, RBF_N_S_ERROR, start, 1);
        case RBF_KW_STOP:
            return rbf_new(p, RBF_N_S_STOP, start, 0);
        case RBF_KW_SYSTEM:
            return rbf_new(p, RBF_N_S_SYSTEM, start, 0);
        case RBF_KW_DIM:
            return parse_decls(p, RBF_N_S_DIM, start, RBF_MSG_EXP_SHARED);
        case RBF_KW_REDIM:
            return parse_decls(p, RBF_N_S_REDIM, start, RBF_MSG_EXP_SHARED_VARIABLE);
        case RBF_KW_COMMON:
            return parse_decls(p, RBF_N_S_COMMON, start, RBF_MSG_EXP_SHARED);
        case RBF_KW_STATIC:
            return parse_decls(p, RBF_N_S_STATIC, start, RBF_MSG_EXP_VARIABLE);
        case RBF_KW_SHARED:
            if(!(p->ctx & RBF_CTX_PROC))
            {
                p->pos = start;
                rbf_fail(p, RBF_MSG_OUTSIDE_PROC);
            }
            return parse_decls(p, RBF_N_S_SHARED, start, RBF_MSG_EXP_VARIABLE);
        case RBF_KW_ERASE:
        {
            rbf_node *n = rbf_new(p, RBF_N_S_ERASE, start, 0);
            do rbf_add(p, n, rbf_parse_variable(p, RBF_MSG_EXP_VARIABLE));
            while(rbf_accept_punct(p, RBF_P_COMMA));
            return n;
        }
        case RBF_KW_CONST:
        {
            rbf_node *n = rbf_new(p, RBF_N_S_CONST, start, 0);
            do
            {
                const rbf_token *t = rbf_peek(p);
                if(t->kind != RBF_TK_NAME) rbf_fail(p, RBF_MSG_EXP_IDENT);
                rbf_node *def = rbf_new(p, RBF_N_CONSTDEF, p->pos, 1);
                def->name     = t->name;
                def->type     = t->type;
                p->pos++;
                rbf_expect_punct(p, RBF_P_EQ, RBF_MSG_EXP_EQ);
                def->kids[0] = rbf_parse_expression(p);
                rbf_add(p, n, def);
            } while(rbf_accept_punct(p, RBF_P_COMMA));
            return n;
        }
        case RBF_KW_DEFINT:
            return parse_deftype(p, start, RB_INTEGER);
        case RBF_KW_DEFLNG:
            return parse_deftype(p, start, RB_LONG);
        case RBF_KW_DEFSNG:
            return parse_deftype(p, start, RB_SINGLE);
        case RBF_KW_DEFDBL:
            return parse_deftype(p, start, RB_DOUBLE);
        case RBF_KW_DEFSTR:
            return parse_deftype(p, start, RB_STRING);
        case RBF_KW_TYPE:
        {
            const rbf_token *t = rbf_peek(p);
            if(t->kind != RBF_TK_NAME) rbf_fail(p, RBF_MSG_EXP_IDENT);
            rbf_node *n = rbf_new(p, RBF_N_S_TYPE, start, 0);
            n->name     = t->name;
            p->pos++;
            rbf_expect_eos(p, RBF_MSG_EXP_IDENT_EOS);
            return n;
        }
        case RBF_KW_DECLARE:
        {
            rbf_keyword which = rbf_accept_kw(p, RBF_KW_SUB)        ? RBF_KW_SUB
                                : rbf_accept_kw(p, RBF_KW_FUNCTION) ? RBF_KW_FUNCTION
                                                                    : RBF_KW_NONE;
            if(which == RBF_KW_NONE) rbf_fail(p, RBF_MSG_EXP_SUB_FUNCTION);
            return parse_proc(p, RBF_N_S_DECLARE, start, which);
        }
        case RBF_KW_SUB:
            return parse_proc(p, RBF_N_S_SUB, start, RBF_KW_SUB);
        case RBF_KW_FUNCTION:
            return parse_proc(p, RBF_N_S_FUNCTION, start, RBF_KW_FUNCTION);
        case RBF_KW_DEF:
            return parse_def(p, start);
        case RBF_KW_SWAP:
            return simple(p, RBF_N_S_SWAP, start, 2);
        case RBF_KW_LSET:
        case RBF_KW_RSET:
        {
            rbf_node *n = rbf_new(p, kw == RBF_KW_LSET ? RBF_N_S_LSET : RBF_N_S_RSET, start, 2);
            n->kids[0]  = rbf_parse_variable(p, RBF_MSG_EXP_VARIABLE);
            rbf_expect_punct(p, RBF_P_EQ, RBF_MSG_EXP_EQ);
            n->kids[1] = rbf_parse_expression(p);
            return n;
        }
        case RBF_KW_READ:
        {
            rbf_node *n = rbf_new(p, RBF_N_S_READ, start, 0);
            do rbf_add(p, n, rbf_parse_variable(p, RBF_MSG_EXP_VARIABLE));
            while(rbf_accept_punct(p, RBF_P_COMMA));
            return n;
        }
        case RBF_KW_OPTION:
        {
            rbf_expect_kw(p, RBF_KW_BASE, RBF_MSG_EXP_BASE);
            const rbf_token *t = rbf_peek(p);
            if(t->kind != RBF_TK_NUMBER || t->type != RB_INTEGER || (t->num.i != 0 && t->num.i != 1))
                rbf_fail(p, RBF_MSG_EXP_ZERO_ONE);
            return simple(p, RBF_N_S_OPTION_BASE, start, 1);
        }
        case RBF_KW_TRON:
            return rbf_new(p, RBF_N_S_TRON, start, 0);
        case RBF_KW_TROFF:
            return rbf_new(p, RBF_N_S_TROFF, start, 0);
        case RBF_KW_RESET:
            return rbf_new(p, RBF_N_S_RESET, start, 0);
        case RBF_KW_RANDOMIZE:
        {
            rbf_node *n = rbf_new(p, RBF_N_S_RANDOMIZE, start, 0);
            if(!rbf_at_eos(p)) rbf_add(p, n, rbf_parse_expression(p));
            return n;
        }
        case RBF_KW_CLEAR:
        {
            rbf_node *n = rbf_new(p, RBF_N_S_CLEAR, start, 0);
            rbf_parse_optional_list(p, n, 3);
            return n;
        }
        default:
        {
            rbf_node *n = rbf_parse_io_statement(p, kw);
            if(n) return n;
            p->pos = start;
            rbf_fail(p, RBF_MSG_EXP_STATEMENT);
        }
    }
}

rbf_node *rbf_parse_statement(rbf_parser *p)
{
    uint32_t         start = p->pos;
    const rbf_token *t     = rbf_peek(p);
    switch(t->kind)
    {
        case RBF_TK_END:
            return rbf_new(p, RBF_N_S_EMPTY, start, 0);
        case RBF_TK_QUOTE:
            p->pos++;
            return comment(p, start, t, true);
        case RBF_TK_PUNCT:
            if(t->v == RBF_P_COLON) return rbf_new(p, RBF_N_S_EMPTY, start, 0);
            break;
        case RBF_TK_NAME:
        case RBF_TK_FNNAME:
            return parse_name_statement(p);
        case RBF_TK_KEYWORD:
            if(t->v == RBF_KW_ELSE && p->if_depth) return rbf_new(p, RBF_N_S_EMPTY, start, 0);
            p->pos++;
            return parse_keyword_statement(p, (rbf_keyword)t->v, start);
        default:
            break;
    }
    rbf_fail(p, RBF_MSG_EXP_STATEMENT);
}

rbf_node *rbf_parse_statements(rbf_parser *p)
{
    rbf_node *block = rbf_new(p, RBF_N_BLOCK, p->pos, 0);
    while(true)
    {
        rbf_add(p, block, rbf_parse_statement(p));
        const rbf_token *t = rbf_peek(p);
        if(t->kind == RBF_TK_QUOTE)
        {
            p->pos++;
            rbf_add(p, block, comment(p, p->pos - 1, t, true));
            t = rbf_peek(p);
        }
        if(t->kind == RBF_TK_END) return block;
        if(!rbf_is_punct(p, RBF_P_COLON)) rbf_fail(p, RBF_MSG_EXP_EOS);
        p->pos++;
        p->tok[p->pos].flags |= RBF_TF_STMT;
    }
}

/* ---- The line --------------------------------------------------------------------------------------------------- */

static void respell(rbf_line *line, rbf_names *names)
{
    for(uint32_t i = 0; i < line->ntokens; i++)
    {
        const rbf_token *t = &line->tokens[i];
        if((t->kind != RBF_TK_NAME && t->kind != RBF_TK_FNNAME) || (t->flags & RBF_TF_UPPER)) continue;
        size_t len = t->len - (t->type != RB_TYPE_NONE);
        rbf_names_respell(names, t->name, line->typed + t->col, len);
    }
}

rbf_line *rbf_line_parse(rbf_names *names, const char *text, size_t len, unsigned ctx)
{
    while(len && (text[len - 1] == '\n' || text[len - 1] == '\r')) len--;
    rbf_line *line = calloc(1, sizeof(*line));
    if(!line) return NULL;
    line->typed = malloc(len + 1);
    if(!line->typed)
    {
        free(line);
        return NULL;
    }
    memcpy(line->typed, text, len);
    line->typed[len] = '\0';
    line->typed_len  = (uint32_t)len;

    rbf_lexed lexed;
    if(!rbf_lex(names, line->typed, len, &lexed))
    {
        free(lexed.tokens);
        free(lexed.pool);
        rbf_line_free(line);
        return NULL;
    }
    line->tokens  = lexed.tokens;
    line->ntokens = lexed.ntokens;
    line->pool    = lexed.pool ? lexed.pool : calloc(1, 1);
    if(!line->pool)
    {
        rbf_line_free(line);
        return NULL;
    }
    if(lexed.error != RBF_MSG_NONE)
    {
        line->error     = lexed.error;
        line->error_col = lexed.error_col;
        return line;
    }

    // A line number, or a label: a name and a colon first on the line.
    rbf_token *tok       = line->tokens;
    uint32_t   label_end = 0;
    if(tok[0].kind == RBF_TK_NUMBER && tok[0].radix == 10 && (tok[0].type == RB_INTEGER || tok[0].type == RB_LONG) &&
       tok[0].num.i <= 65529)
    {
        line->label_kind = RBF_LABEL_NUMBER;
        line->label      = (uint32_t)tok[0].num.i;
        line->first      = 1;
        label_end        = (uint32_t)tok[0].col + tok[0].len;
    }
    else if(tok[0].kind == RBF_TK_NAME && tok[0].type == RB_TYPE_NONE && tok[1].kind == RBF_TK_PUNCT &&
            tok[1].v == RBF_P_COLON)
    {
        line->label_kind = RBF_LABEL_NAME;
        line->label      = tok[0].name;
        line->first      = 2;
        label_end        = (uint32_t)tok[1].col + 1;
    }
    line->indent     = label_end;
    line->indent_len = tok[line->first].kind == RBF_TK_END ? 0 : tok[line->first].col - label_end;

    rbf_parser *p = calloc(1, sizeof(*p));
    if(!p)
    {
        rbf_line_free(line);
        return NULL;
    }
    p->line  = line;
    p->names = names;
    p->tok   = line->tokens;
    p->pos   = line->first;
    p->ctx   = ctx;
    if(setjmp(p->fail) == 0)
    {
        line->body = rbf_parse_statements(p);
        respell(line, names);
        rbf_line_set_lcols(line, names);
    }
    else if(p->error == RBF_MSG_NONE)
    {
        free(p);
        rbf_line_free(line);
        return NULL;
    }
    else
    {
        line->error     = p->error;
        line->error_col = p->error_col;
        line->body      = NULL;
    }
    free(p);
    return line;
}

void rbf_line_free(rbf_line *line)
{
    if(!line) return;
    free(line->typed);
    free(line->tokens);
    free(line->pool);
    rbf_arena_free(line->arena);
    free(line);
}