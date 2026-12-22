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
 * @file expr.c
 * @brief The parser's helpers, and expressions with QBasic's precedence and its built-in functions (D320).
 *
 * The precedence, from the tightest: ^, the sign, * and /, the backslash, MOD, + and -, the relations, NOT, AND, OR,
 * XOR, EQV, IMP. A sign may follow ^ and the other operators (`2 ^ -1`, `a * -b`), and binds looser than ^
 * (`-a ^ 2` is -(a ^ 2)). NOT may start any operand and takes the relation that follows it.
 */

#include <string.h>

#include "front/internal.h"

/* ---- Helpers ---------------------------------------------------------------------------------------------------- */

rbf_node *rbf_new(rbf_parser *p, rbf_node_kind kind, uint32_t tok, uint32_t nkids)
{
    rbf_node *n = rbf_arena_alloc(&p->line->arena, sizeof(rbf_node), &p->fail);
    n->kind     = (uint16_t)kind;
    n->tok      = (uint16_t)tok;
    n->name     = RBF_NO_NAME;
    if(nkids)
    {
        n->kids  = rbf_arena_alloc(&p->line->arena, nkids * sizeof(rbf_node *), &p->fail);
        n->nkids = nkids;
    }
    return n;
}

void rbf_add(rbf_parser *p, rbf_node *node, rbf_node *kid)
{
    // Children grow by doubling within the arena; the old array is left there.
    uint32_t n = node->nkids;
    if(n == 0 || (n & (n - 1)) == 0)
    {
        uint32_t   cap  = n ? n * 2 : 4;
        rbf_node **more = rbf_arena_alloc(&p->line->arena, cap * sizeof(rbf_node *), &p->fail);
        if(n) memcpy(more, node->kids, n * sizeof(rbf_node *));
        node->kids = more;
    }
    node->kids[node->nkids++] = kid;
}

_Noreturn void rbf_fail(rbf_parser *p, rbf_msg msg)
{
    p->error     = msg;
    p->error_col = p->tok[p->pos].col;
    longjmp(p->fail, 1);
}

const rbf_token *rbf_peek(const rbf_parser *p) { return &p->tok[p->pos]; }

const rbf_token *rbf_peek_at(const rbf_parser *p, uint32_t ahead)
{
    uint32_t i = p->pos;
    while(ahead-- && p->tok[i].kind != RBF_TK_END) i++;
    return &p->tok[i];
}

bool rbf_is_kw(const rbf_parser *p, rbf_keyword kw)
{
    const rbf_token *t = rbf_peek(p);
    return t->kind == RBF_TK_KEYWORD && t->v == kw;
}

bool rbf_is_punct(const rbf_parser *p, rbf_punct punct)
{
    const rbf_token *t = rbf_peek(p);
    return t->kind == RBF_TK_PUNCT && t->v == punct;
}

bool rbf_accept_kw(rbf_parser *p, rbf_keyword kw)
{
    if(!rbf_is_kw(p, kw)) return false;
    p->pos++;
    return true;
}

bool rbf_accept_punct(rbf_parser *p, rbf_punct punct)
{
    if(!rbf_is_punct(p, punct)) return false;
    p->pos++;
    return true;
}

void rbf_expect_kw(rbf_parser *p, rbf_keyword kw, rbf_msg msg)
{
    if(!rbf_accept_kw(p, kw)) rbf_fail(p, msg);
}

void rbf_expect_punct(rbf_parser *p, rbf_punct punct, rbf_msg msg)
{
    if(!rbf_accept_punct(p, punct)) rbf_fail(p, msg);
}

bool rbf_at_eos(const rbf_parser *p)
{
    const rbf_token *t = rbf_peek(p);
    if(t->kind == RBF_TK_END || t->kind == RBF_TK_QUOTE) return true;
    if(t->kind == RBF_TK_PUNCT && t->v == RBF_P_COLON) return true;
    return t->kind == RBF_TK_KEYWORD && t->v == RBF_KW_ELSE && p->if_depth > 0;
}

void rbf_expect_eos(rbf_parser *p, rbf_msg msg)
{
    if(!rbf_at_eos(p)) rbf_fail(p, msg);
}

bool rbf_starts_expression(const rbf_parser *p)
{
    const rbf_token *t = rbf_peek(p);
    switch(t->kind)
    {
        case RBF_TK_NAME:
        case RBF_TK_FNNAME:
        case RBF_TK_NUMBER:
        case RBF_TK_STRING:
            return true;
        case RBF_TK_PUNCT:
            return t->v == RBF_P_LPAREN || t->v == RBF_P_MINUS || t->v == RBF_P_PLUS;
        case RBF_TK_KEYWORD:
            return t->v == RBF_KW_NOT || (rbf_keyword_flags((rbf_keyword)t->v) & RBF_KWF_FUNC);
        default:
            return false;
    }
}

/* ---- Built-in functions ----------------------------------------------------------------------------------------- */

#define ARG_HASH1  0x01u  ///< The first argument may have a # before it
#define ARG_HASH2  0x02u  ///< The second argument may have a # before it
#define ARG_OPTPAR 0x04u  ///< The parentheses may be left out (RND)

typedef struct
{
    uint16_t kw;
    uint8_t  min;
    uint8_t  max;
    uint8_t  flags;
} builtin_shape;

static const builtin_shape builtins[] = {
    {      RBF_KW_ABS, 1, 1,          0},
    {      RBF_KW_ASC, 1, 1,          0},
    {      RBF_KW_ATN, 1, 1,          0},
    {     RBF_KW_CDBL, 1, 1,          0},
    {    RBF_KW_CHR_S, 1, 1,          0},
    {     RBF_KW_CINT, 1, 1,          0},
    {     RBF_KW_CLNG, 1, 1,          0},
    {      RBF_KW_COS, 1, 1,          0},
    {     RBF_KW_CSNG, 1, 1,          0},
    {      RBF_KW_CVD, 1, 1,          0},
    {   RBF_KW_CVDMBF, 1, 1,          0},
    {      RBF_KW_CVI, 1, 1,          0},
    {      RBF_KW_CVL, 1, 1,          0},
    {      RBF_KW_CVS, 1, 1,          0},
    {   RBF_KW_CVSMBF, 1, 1,          0},
    {RBF_KW_ENVIRON_S, 1, 1,          0},
    {      RBF_KW_EOF, 1, 1,          0},
    {      RBF_KW_EXP, 1, 1,          0},
    { RBF_KW_FILEATTR, 2, 2,          0},
    {      RBF_KW_FIX, 1, 1,          0},
    {      RBF_KW_FRE, 1, 1,          0},
    {    RBF_KW_HEX_S, 1, 1,          0},
    {      RBF_KW_INP, 1, 1,          0},
    {  RBF_KW_INPUT_S, 1, 2,  ARG_HASH2},
    {    RBF_KW_INSTR, 2, 3,          0},
    {      RBF_KW_INT, 1, 1,          0},
    {  RBF_KW_IOCTL_S, 1, 1,  ARG_HASH1},
    {   RBF_KW_LBOUND, 1, 2,          0},
    {  RBF_KW_LCASE_S, 1, 1,          0},
    {   RBF_KW_LEFT_S, 2, 2,          0},
    {      RBF_KW_LEN, 1, 1,          0},
    {      RBF_KW_LOC, 1, 1,          0},
    {      RBF_KW_LOF, 1, 1,          0},
    {      RBF_KW_LOG, 1, 1,          0},
    {     RBF_KW_LPOS, 1, 1,          0},
    {  RBF_KW_LTRIM_S, 1, 1,          0},
    {    RBF_KW_MID_S, 2, 3,          0},
    {    RBF_KW_MKD_S, 1, 1,          0},
    { RBF_KW_MKDMBF_S, 1, 1,          0},
    {    RBF_KW_MKI_S, 1, 1,          0},
    {    RBF_KW_MKL_S, 1, 1,          0},
    {    RBF_KW_MKS_S, 1, 1,          0},
    { RBF_KW_MKSMBF_S, 1, 1,          0},
    {    RBF_KW_OCT_S, 1, 1,          0},
    {     RBF_KW_PEEK, 1, 1,          0},
    {      RBF_KW_PEN, 1, 1,          0},
    {     RBF_KW_PLAY, 1, 1,          0},
    {     RBF_KW_PMAP, 2, 2,          0},
    {    RBF_KW_POINT, 1, 2,          0},
    {      RBF_KW_POS, 1, 1,          0},
    {  RBF_KW_RIGHT_S, 2, 2,          0},
    {      RBF_KW_RND, 1, 1, ARG_OPTPAR},
    {  RBF_KW_RTRIM_S, 1, 1,          0},
    {     RBF_KW_SADD, 1, 1,          0},
    {   RBF_KW_SCREEN, 2, 3,          0},
    {     RBF_KW_SEEK, 1, 1,          0},
    {   RBF_KW_SETMEM, 1, 1,          0},
    {      RBF_KW_SGN, 1, 1,          0},
    {      RBF_KW_SIN, 1, 1,          0},
    {  RBF_KW_SPACE_S, 1, 1,          0},
    {      RBF_KW_SPC, 1, 1,          0},
    {      RBF_KW_SQR, 1, 1,          0},
    {    RBF_KW_STICK, 1, 1,          0},
    {    RBF_KW_STR_S, 1, 1,          0},
    {    RBF_KW_STRIG, 1, 1,          0},
    { RBF_KW_STRING_S, 2, 2,          0},
    {      RBF_KW_TAB, 1, 1,          0},
    {      RBF_KW_TAN, 1, 1,          0},
    {   RBF_KW_UBOUND, 1, 2,          0},
    {  RBF_KW_UCASE_S, 1, 1,          0},
    {      RBF_KW_VAL, 1, 1,          0},
    {   RBF_KW_VARPTR, 1, 1,          0},
    { RBF_KW_VARPTR_S, 1, 1,          0},
    {   RBF_KW_VARSEG, 1, 1,          0},
};

static const builtin_shape *find_builtin(rbf_keyword kw)
{
    for(size_t i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++)
        if(builtins[i].kw == kw) return &builtins[i];
    return NULL;
}

static rbf_node *parse_builtin(rbf_parser *p)
{
    uint32_t    start = p->pos;
    rbf_keyword kw    = (rbf_keyword)rbf_peek(p)->v;
    p->pos++;
    rbf_node *n = rbf_new(p, RBF_N_BUILTIN, start, 0);
    n->kw       = (uint16_t)kw;
    if(rbf_keyword_flags(kw) & RBF_KWF_NOPAREN) return n;

    const builtin_shape *shape = find_builtin(kw);
    if(!shape) rbf_fail(p, RBF_MSG_EXP_EXPRESSION);
    if(!rbf_is_punct(p, RBF_P_LPAREN))
    {
        if(shape->flags & ARG_OPTPAR) return n;
        rbf_fail(p, RBF_MSG_EXP_LPAREN);
    }
    p->tok[p->pos].flags |= RBF_TF_TIGHT;
    p->pos++;
    for(unsigned i = 0; i < shape->max; i++)
    {
        if(((i == 0 && (shape->flags & ARG_HASH1)) || (i == 1 && (shape->flags & ARG_HASH2))) &&
           rbf_accept_punct(p, RBF_P_HASH))
            n->flags |= RBF_F_HASH;
        rbf_add(p, n, rbf_parse_expression(p));
        if(i + 1 < shape->min)
            rbf_expect_punct(p, RBF_P_COMMA, RBF_MSG_EXP_COMMA);
        else if(i + 1 < shape->max)
        {
            if(rbf_accept_punct(p, RBF_P_COMMA)) continue;
            rbf_expect_punct(p, RBF_P_RPAREN, RBF_MSG_EXP_COMMA_RPAREN);
            return n;
        }
    }
    rbf_expect_punct(p, RBF_P_RPAREN, RBF_MSG_EXP_RPAREN);
    return n;
}

/* ---- Names ------------------------------------------------------------------------------------------------------ */

/** Arguments in parentheses after a name, the ( being the next token: `()` is an array named whole. */
static void parse_args(rbf_parser *p, rbf_node *n)
{
    p->pos++;
    n->flags |= RBF_F_PARENS;
    if(rbf_accept_punct(p, RBF_P_RPAREN)) return;
    do rbf_add(p, n, rbf_parse_expression(p));
    while(rbf_accept_punct(p, RBF_P_COMMA));
    rbf_expect_punct(p, RBF_P_RPAREN, RBF_MSG_EXP_RPAREN);
}

rbf_node *rbf_parse_name_ref(rbf_parser *p)
{
    uint32_t         start = p->pos;
    const rbf_token *t     = rbf_peek(p);
    rbf_node        *n     = rbf_new(p, t->kind == RBF_TK_FNNAME ? RBF_N_FN : RBF_N_VAR, start, 0);
    n->name                = t->name;
    n->type                = t->type;
    if(t->kind == RBF_TK_NAME && strchr(rbf_names_text(p->names, t->name), '.')) n->flags |= RBF_F_DOTTED;
    p->pos++;
    if(rbf_is_punct(p, RBF_P_LPAREN)) parse_args(p, n);
    // Elements of a record that is an array's element: a(1).b
    while(n->flags & RBF_F_PARENS && rbf_is_punct(p, RBF_P_DOT))
    {
        p->pos++;
        const rbf_token *e = rbf_peek(p);
        if(e->kind != RBF_TK_NAME) rbf_fail(p, RBF_MSG_EXP_IDENT);
        rbf_node *m = rbf_new(p, RBF_N_MEMBER, start, 1);
        m->kids[0]  = n;
        m->name     = e->name;
        m->type     = e->type;
        p->pos++;
        n = m;
    }
    return n;
}

rbf_node *rbf_parse_variable(rbf_parser *p, rbf_msg msg)
{
    if(rbf_peek(p)->kind != RBF_TK_NAME) rbf_fail(p, msg);
    return rbf_parse_name_ref(p);
}

/* ---- Expressions ------------------------------------------------------------------------------------------------ */

static rbf_node *parse_neg(rbf_parser *p);
static rbf_node *parse_not(rbf_parser *p);

static rbf_node *binary(rbf_parser *p, rbf_op op, rbf_node *left, rbf_node *right)
{
    rbf_node *n = rbf_new(p, RBF_N_BINARY, left->tok, 2);
    n->op       = (uint8_t)op;
    n->kids[0]  = left;
    n->kids[1]  = right;
    return n;
}

static rbf_node *parse_primary(rbf_parser *p)
{
    uint32_t         start = p->pos;
    const rbf_token *t     = rbf_peek(p);
    switch(t->kind)
    {
        case RBF_TK_NUMBER:
        {
            rbf_node *n = rbf_new(p, RBF_N_NUM, start, 0);
            n->type     = t->type;
            n->num.d    = t->num.d;
            if(t->type == RB_INTEGER || t->type == RB_LONG) n->num.i = t->num.i;
            p->pos++;
            return n;
        }
        case RBF_TK_STRING:
        {
            rbf_node *n = rbf_new(p, RBF_N_STR, start, 0);
            n->text     = p->line->pool + t->text;
            n->textlen  = t->textlen;
            p->pos++;
            return n;
        }
        case RBF_TK_NAME:
        case RBF_TK_FNNAME:
            return rbf_parse_name_ref(p);
        case RBF_TK_PUNCT:
            if(t->v == RBF_P_LPAREN)
            {
                p->pos++;
                rbf_node *n = rbf_new(p, RBF_N_PAREN, start, 1);
                n->kids[0]  = rbf_parse_expression(p);
                rbf_expect_punct(p, RBF_P_RPAREN, RBF_MSG_EXP_RPAREN);
                return n;
            }
            break;
        case RBF_TK_KEYWORD:
            if(t->v == RBF_KW_NOT) return parse_not(p);
            if(rbf_keyword_flags((rbf_keyword)t->v) & RBF_KWF_FUNC) return parse_builtin(p);
            break;
        default:
            break;
    }
    rbf_fail(p, RBF_MSG_EXP_EXPRESSION);
}

static rbf_node *parse_pow(rbf_parser *p)
{
    rbf_node *left = parse_primary(p);
    while(rbf_accept_punct(p, RBF_P_POW))
    {
        rbf_node *right =
            (rbf_is_punct(p, RBF_P_MINUS) || rbf_is_punct(p, RBF_P_PLUS)) ? parse_neg(p) : parse_primary(p);
        left = binary(p, RBF_OP_POW, left, right);
    }
    return left;
}

static rbf_node *parse_neg(rbf_parser *p)
{
    uint32_t start = p->pos;
    if(rbf_is_punct(p, RBF_P_MINUS) || rbf_is_punct(p, RBF_P_PLUS))
    {
        bool minus = rbf_is_punct(p, RBF_P_MINUS);
        p->tok[p->pos].flags |= RBF_TF_UNARY;
        p->pos++;
        rbf_node *n = rbf_new(p, minus ? RBF_N_NEG : RBF_N_PLUS, start, 1);
        n->kids[0]  = parse_neg(p);
        return n;
    }
    return parse_pow(p);
}

static rbf_node *parse_mul(rbf_parser *p)
{
    rbf_node *left = parse_neg(p);
    while(true)
    {
        rbf_op op = rbf_is_punct(p, RBF_P_MUL) ? RBF_OP_MUL : rbf_is_punct(p, RBF_P_DIV) ? RBF_OP_DIV : RBF_OP_NONE;
        if(op == RBF_OP_NONE) return left;
        p->pos++;
        left = binary(p, op, left, parse_neg(p));
    }
}

static rbf_node *parse_idiv(rbf_parser *p)
{
    rbf_node *left = parse_mul(p);
    while(rbf_accept_punct(p, RBF_P_IDIV)) left = binary(p, RBF_OP_IDIV, left, parse_mul(p));
    return left;
}

static rbf_node *parse_mod(rbf_parser *p)
{
    rbf_node *left = parse_idiv(p);
    while(rbf_accept_kw(p, RBF_KW_MOD)) left = binary(p, RBF_OP_MOD, left, parse_idiv(p));
    return left;
}

static rbf_node *parse_add(rbf_parser *p)
{
    rbf_node *left = parse_mod(p);
    while(true)
    {
        rbf_op op = rbf_is_punct(p, RBF_P_PLUS) ? RBF_OP_ADD : rbf_is_punct(p, RBF_P_MINUS) ? RBF_OP_SUB : RBF_OP_NONE;
        if(op == RBF_OP_NONE) return left;
        p->pos++;
        left = binary(p, op, left, parse_mod(p));
    }
}

/** The relation a token is, or RBF_OP_NONE. */
rbf_op rbf_relation(const rbf_token *t)
{
    if(t->kind != RBF_TK_PUNCT) return RBF_OP_NONE;
    switch(t->v)
    {
        case RBF_P_EQ:
            return RBF_OP_EQ;
        case RBF_P_NE:
            return RBF_OP_NE;
        case RBF_P_LT:
            return RBF_OP_LT;
        case RBF_P_GT:
            return RBF_OP_GT;
        case RBF_P_LE:
            return RBF_OP_LE;
        case RBF_P_GE:
            return RBF_OP_GE;
        default:
            return RBF_OP_NONE;
    }
}

static rbf_node *parse_rel(rbf_parser *p)
{
    rbf_node *left = parse_add(p);
    while(true)
    {
        rbf_op op = rbf_relation(rbf_peek(p));
        if(op == RBF_OP_NONE) return left;
        p->pos++;
        left = binary(p, op, left, parse_add(p));
    }
}

static rbf_node *parse_not(rbf_parser *p)
{
    uint32_t start = p->pos;
    if(rbf_accept_kw(p, RBF_KW_NOT))
    {
        rbf_node *n = rbf_new(p, RBF_N_NOT, start, 1);
        n->kids[0]  = parse_not(p);
        return n;
    }
    return parse_rel(p);
}

static rbf_node *parse_logic(rbf_parser *p, int level)
{
    static const rbf_keyword kws[] = {RBF_KW_IMP, RBF_KW_EQV, RBF_KW_XOR, RBF_KW_OR, RBF_KW_AND};
    static const rbf_op      ops[] = {RBF_OP_IMP, RBF_OP_EQV, RBF_OP_XOR, RBF_OP_OR, RBF_OP_AND};
    if(level == 5) return parse_not(p);
    rbf_node *left = parse_logic(p, level + 1);
    while(rbf_accept_kw(p, kws[level])) left = binary(p, ops[level], left, parse_logic(p, level + 1));
    return left;
}

rbf_node *rbf_parse_expression(rbf_parser *p) { return parse_logic(p, 0); }