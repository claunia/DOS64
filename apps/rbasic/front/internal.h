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
 * @file internal.h
 * @brief What the front end's files share and no other part of RBASIC uses: the arena, the lexer and the parser.
 */

#ifndef RBASIC_FRONT_INTERNAL_H
#define RBASIC_FRONT_INTERNAL_H

#include <setjmp.h>

#include "front/front.h"

/** A line's memory: chunks freed together with the line. */
struct rbf_arena
{
    struct rbf_arena *next;
    size_t            used;
    size_t            size;
    max_align_t       data[];
};

rbf_arena *rbf_arena_new(size_t size);
void       rbf_arena_free(rbf_arena *arena);
/** @p size bytes from the arena, zeroed; never NULL (the arena grows; a failure longjmps through @p oom). */
void      *rbf_arena_alloc(rbf_arena **arena, size_t size, jmp_buf *oom);

/** The longest name, without its suffix, as QBasic takes it. */
#define RBF_NAME_MAX 40

/** The result of the lexer: the tokens and the pool of texts, both from malloc(). */
typedef struct
{
    rbf_token *tokens;
    uint32_t   ntokens;
    uint32_t   cap;
    char      *pool;
    uint32_t   pool_len;
    uint32_t   pool_cap;
    rbf_msg    error;  ///< A lexical error (an illegal number, a name too long), RBF_MSG_NONE if none
    uint16_t   error_col;
} rbf_lexed;

/** Splits a line into tokens; names are interned in @p names without changing their spelling. False if out of memory.
 */
bool rbf_lex(rbf_names *names, const char *text, size_t len, rbf_lexed *out);

/** The parser's state while it reads one line. */
typedef struct
{
    rbf_line  *line;
    rbf_names *names;
    rbf_token *tok;       ///< The line's tokens
    uint32_t   pos;       ///< The next token
    unsigned   ctx;       ///< RBF_CTX_*
    unsigned   if_depth;  ///< How many IFs in one line the statement is in: ELSE ends their statements
    jmp_buf    fail;      ///< Where a syntax error or a lack of memory goes
    rbf_msg    error;
    uint16_t   error_col;
} rbf_parser;

/** Parses the line's statements from token @p p->pos; the line's body on success, else longjmps. */
rbf_node *rbf_parse_statements(rbf_parser *p);

/* Helpers of the parser, shared by its files. */
rbf_node        *rbf_new(rbf_parser *p, rbf_node_kind kind, uint32_t tok, uint32_t nkids);
void             rbf_add(rbf_parser *p, rbf_node *node, rbf_node *kid);
_Noreturn void   rbf_fail(rbf_parser *p, rbf_msg msg);
const rbf_token *rbf_peek(const rbf_parser *p);
const rbf_token *rbf_peek_at(const rbf_parser *p, uint32_t ahead);
bool             rbf_is_kw(const rbf_parser *p, rbf_keyword kw);
bool             rbf_is_punct(const rbf_parser *p, rbf_punct punct);
bool             rbf_accept_kw(rbf_parser *p, rbf_keyword kw);
bool             rbf_accept_punct(rbf_parser *p, rbf_punct punct);
void             rbf_expect_kw(rbf_parser *p, rbf_keyword kw, rbf_msg msg);
void             rbf_expect_punct(rbf_parser *p, rbf_punct punct, rbf_msg msg);
bool             rbf_at_eos(const rbf_parser *p);
void             rbf_expect_eos(rbf_parser *p, rbf_msg msg);
bool             rbf_starts_expression(const rbf_parser *p);
rbf_node        *rbf_parse_expression(rbf_parser *p);
rbf_node        *rbf_parse_variable(rbf_parser *p, rbf_msg msg);
rbf_node        *rbf_parse_name_ref(rbf_parser *p);
rbf_op           rbf_relation(const rbf_token *t);
rbf_node        *rbf_parse_label(rbf_parser *p, rbf_msg msg);
rbf_node        *rbf_parse_statement(rbf_parser *p);
rbf_node        *rbf_parse_astype(rbf_parser *p, bool any, bool fixed);
void             rbf_parse_optional_list(rbf_parser *p, rbf_node *n, unsigned max);
/** The statements of the screen, files, devices, graphics and sound; NULL if @p kw starts none of them. */
rbf_node        *rbf_parse_io_statement(rbf_parser *p, rbf_keyword kw);

/** Sets each token's column in the listing; called once the line is parsed. */
void rbf_line_set_lcols(rbf_line *line, const rbf_names *names);

/** Writes a number constant as QBasic lists it, with its suffix where QBasic writes one; returns the length. */
size_t rbf_format_number(const rbf_token *tok, char *buf);

#endif