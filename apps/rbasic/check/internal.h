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
 * @brief What the checker's files share: its context, its symbols, values and blocks (D323).
 */

#ifndef RBASIC_CHECK_INTERNAL_H
#define RBASIC_CHECK_INTERNAL_H

#include "check/check.h"
#include "runtime/number.h"

#include <setjmp.h>

/** A constant's value: a number of one of the four types, or a string. */
typedef struct
{
    rb_type     type;  ///< RB_INTEGER to RB_DOUBLE, or RB_STRING
    rbrt_num    num;
    const char *s;
    uint32_t    len;
} rbc_kval;

/* What a symbol is. */
#define RBC_VAR   1
#define RBC_ARRAY 2
#define RBC_CONST 3

/** A variable, an array or a constant of a scope. */
typedef struct
{
    uint32_t name;
    uint8_t  kind;     ///< RBC_VAR, RBC_ARRAY or RBC_CONST
    uint8_t  btype;    ///< rb_type
    uint8_t  as;       ///< Declared with AS: no other suffix may name it
    uint8_t  shared;   ///< Module scope: DIM SHARED or COMMON SHARED, seen by every procedure
    uint8_t  ndims;    ///< An array's dimensions, 0 while not known
    uint8_t  dynamic;  ///< A dynamic array
    uint8_t  dimmed;   ///< An array given its bounds: by DIM, REDIM, or by its first use
    uint8_t  pad;
    uint32_t width;  ///< A fixed-length string's
    uint32_t utype;  ///< A record's type
    int32_t  op;     ///< Its operand
    rbc_kval k;      ///< A constant's value
} rbc_sym;

typedef struct
{
    rbc_sym *v;
    uint32_t n;
    uint32_t cap;
} rbc_scope;

/** A growing list of instruction indexes, the jumps to patch when their target is known. */
typedef struct
{
    uint32_t *v;
    uint32_t  n;
    uint32_t  cap;
} rbc_list;

/* Blocks. */
#define RBC_BLK_IF     1
#define RBC_BLK_SELECT 2
#define RBC_BLK_FOR    3
#define RBC_BLK_DO     4
#define RBC_BLK_WHILE  5

/** A value: an operand with its storage type and its QBasic type, or a constant. */
typedef struct
{
    int32_t         op;
    uint8_t         st;       ///< rbir_type of the operand
    uint8_t         bt;       ///< rb_type
    uint8_t         isconst;  ///< A constant, in k, not yet in an operand
    uint8_t         lvalue;   ///< A variable, an element or a record's element: it can be passed by reference
    uint32_t        width;    ///< A fixed-length string's width
    uint32_t        utype;    ///< A record's type
    rbc_kval        k;
    const rbf_node *node;  ///< Where it is, for errors
} rbc_val;

/** An open block. */
typedef struct
{
    uint8_t         kind;
    uint8_t         had_else;
    uint8_t         had_case;
    int8_t          step_sign;  ///< FOR: 1 or -1 when the step is a constant, 0 otherwise
    uint32_t        line;
    const rbf_node *node;
    uint32_t        top;    ///< A loop's first instruction
    rbc_list        exits;  ///< EXIT FOR, EXIT DO, and a loop's test
    rbc_list        ends;   ///< Jumps to END IF or END SELECT
    rbc_list        next;   ///< Jumps to the next ELSEIF or CASE
    rbc_val         var;    ///< FOR's variable, SELECT's value
    int32_t         limit;
    int32_t         step;
    uint32_t        mark;  ///< SELECT's statement, whose RESUME NEXT goes past its END SELECT
} rbc_block;

/** A label defined in a procedure: a line number or a name, and its instruction. */
typedef struct
{
    uint8_t  kind;  ///< RBF_LABEL_NUMBER or RBF_LABEL_NAME
    uint32_t value;
    uint32_t insn;
    uint32_t line;  ///< Its line, for RESTORE
    uint32_t tok;
} rbc_labeldef;

/** A jump to a label, patched when the procedure ends. */
typedef struct
{
    const rbf_node *label;
    uint32_t        insn;
    uint8_t         field;    ///< 0: the instruction's a, 1: its b
    uint8_t         restore;  ///< A RESTORE: the operand is a DATA item
    uint32_t        line;
    const rbf_node *at;  ///< Where an error is reported
} rbc_labelref;

/** A parameter of a procedure. */
typedef struct
{
    uint32_t name;
    uint8_t  btype;
    uint8_t  array;
    uint8_t  as;  ///< Declared with AS: its name takes no other suffix; else its suffix or DEFtype is part of it
    uint32_t utype;
} rbc_param;

/* Procedure kinds, as rbir's. */

/** A procedure's signature: a SUB, a FUNCTION or a DEF FN. */
typedef struct
{
    uint32_t   name;
    uint8_t    kind;   ///< RBIR_PROC_SUB, RBIR_PROC_FUNCTION or RBIR_PROC_DEFFN
    uint8_t    btype;  ///< A function's result
    uint8_t    is_static;
    uint32_t   ir;    ///< Its IR procedure
    uint32_t   src;   ///< Its procedure in the program, for a SUB or a FUNCTION
    uint32_t   line;  ///< Its SUB or FUNCTION line in that procedure
    rbc_param *params;
    uint32_t   nparams;
} rbc_sig;

/** The procedure being lowered. */
typedef struct rbc_proc rbc_proc;

struct rbc_proc
{
    rbc_proc     *parent;  ///< A DEF FN's module
    rbir_proc    *ir;
    uint32_t      irindex;
    uint32_t      src;  ///< Its procedure in the program
    uint8_t       kind;
    uint8_t       is_static;  ///< A STATIC SUB or FUNCTION: its variables are kept
    uint8_t       dynamic;    ///< $DYNAMIC
    rbc_sig      *sig;        ///< A SUB's, FUNCTION's or DEF FN's
    rbc_scope     loc;
    uint8_t       deftype[26];
    int32_t       erl;
    rbc_block    *blocks;
    uint32_t      nblocks;
    uint32_t      cblocks;
    rbc_labeldef *labels;
    uint32_t      nlabels;
    uint32_t      clabels;
    rbc_labelref *refs;
    uint32_t      nrefs;
    uint32_t      crefs;
    rbc_list      exitproc;  ///< EXIT SUB, EXIT FUNCTION, EXIT DEF
    /* Temporaries: a pool of slots by type, used anew by each statement. */
    rbc_list      pool[RBIR_TYPE_COUNT];
    uint32_t      used[RBIR_TYPE_COUNT];
    rbc_list      blocks_of[8];  ///< Runs of 1 to 8 INTEGER slots for subscripts and bounds
    uint32_t      used_blocks[8];
};

/** The checker. */
typedef struct
{
    const rbf_program *prog;
    rbir_program      *ir;
    rbc_error         *err;
    jmp_buf            fail;
    rbc_scope          glob;
    rbc_sig           *sigs;
    uint32_t           nsigs;
    uint32_t           csigs;
    rbc_proc          *cur;
    rbc_proc          *deffn;  ///< The DEF FN block being lowered, which the module's lines continue after
    uint32_t           line;   ///< The line of cur's procedure being lowered
    int                option_base;
    bool               base_set;
    bool               any_array;
    uint32_t         **datamap;      ///< For each procedure and line, the first DATA item at or after it
    rbc_labeldef      *main_labels;  ///< The main module's labels, kept for the jumps to them from anywhere
    uint32_t           nmain_labels;

    struct rbc_modref
    {
        const rbf_node *label;
        const rbf_node *at;
        uint32_t        irproc;  ///< The IR procedure of the jump
        uint32_t        insn;
        uint32_t        src;  ///< Its procedure in the program and its line, for the error
        uint32_t        line;
    } *modrefs;

    uint32_t nmodrefs;
    uint32_t cmodrefs;
    /** The variable or array that holds what the last rbc_lvalue() named: VARPTR's and CALL ABSOLUTE's block. */
    rbc_val  holder;
} rbc_ctx;

/* check.c */
_Noreturn void rbc_fail(rbc_ctx *c, rbc_msg msg, const rbf_node *at);
_Noreturn void rbc_oom(rbc_ctx *c);
_Noreturn void rbc_fail_tok(rbc_ctx *c, rbc_msg msg, uint32_t tok);
void           rbc_read_params(rbc_ctx *c, rbc_sig *sig, const rbf_node *n, uint32_t first);
/** DECLARE: what it says of a SUB or FUNCTION the program has must be what its definition says. */
void           rbc_check_declare(rbc_ctx *c, const rbf_node *s);
void           rbc_list_add(rbc_ctx *c, rbc_list *l, uint32_t v);
void           rbc_patch(rbc_ctx *c, rbc_list *l, uint32_t target);
uint32_t rbc_emit(rbc_ctx *c, rbir_opcode op, rbir_type t, rbir_type t2, uint8_t x, int32_t a, int32_t b, int32_t c3);
uint32_t rbc_here(rbc_ctx *c);
const char *rbc_name(rbc_ctx *c, uint32_t name);
rbir_type   rbc_value_type(rb_type bt);
rbir_type   rbc_storage_type(rb_type bt);
int32_t     rbc_temp(rbc_ctx *c, rbir_type t);
int32_t     rbc_temp_block(rbc_ctx *c, uint32_t n);
int32_t     rbc_hidden(rbc_ctx *c, rbir_type t, uint32_t size);
void        rbc_reset_temps(rbc_ctx *c);
rb_type     rbc_default_type(rbc_ctx *c, uint32_t name);
rbc_sym    *rbc_find(rbc_scope *s, uint32_t name, uint8_t kind);
rbc_sym    *rbc_add(rbc_ctx *c, rbc_scope *s, const rbc_sym *sym);
rbc_sig    *rbc_find_sig(rbc_ctx *c, uint32_t name, int kind);
int32_t     rbc_new_var_slot(rbc_ctx *c, rb_type bt, uint32_t width, uint32_t utype, uint32_t name, bool global);
uint32_t    rbc_utype_find(rbc_ctx *c, uint32_t name);
uint32_t    rbc_utype_size(rbc_ctx *c, uint32_t ut);

/** An argument of a runtime function: an operand, its type, and whether it is passed by reference (ARG's x). */
typedef struct
{
    int32_t op;
    uint8_t t;
    uint8_t ref;
} rbc_arg;

/* expr.c */
/** Emits RT and its ARGs; returns the result's new temporary, or RBIR_NO_OP for RBIR_VOID. */
int32_t    rbc_rt(rbc_ctx *c, rbir_rt fn, rbir_type result, const rbc_arg *args, uint32_t n);
rbc_val    rbc_mkval(int32_t op, rbir_type st, rb_type bt, const rbf_node *n);
/** A value's operand in its own value type (a SINGLE variable widened, a fixed string made a string). */
rbc_val    rbc_load(rbc_ctx *c, rbc_val v);
rbc_val    rbc_expr(rbc_ctx *c, const rbf_node *n);
/** A variable, an element or a record's element; c->holder is then the variable or array that holds it. */
rbc_val    rbc_lvalue(rbc_ctx *c, const rbf_node *n, bool assign);
/** CALL ABSOLUTE ([arguments,] offset): each argument by reference, or a temporary of an expression's own type. */
void       rbc_call_absolute(rbc_ctx *c, const rbf_node *n);
int32_t    rbc_as(rbc_ctx *c, rbc_val v, rbir_type st, uint32_t width);
rbc_val    rbc_convert(rbc_ctx *c, rbc_val v, rb_type bt);
void       rbc_store(rbc_ctx *c, rbc_val dst, rbc_val v, const rbf_node *at);
rbc_kval   rbc_const_expr(rbc_ctx *c, const rbf_node *n);
rbc_sym   *rbc_var_sym(rbc_ctx *c, const rbf_node *n, uint32_t name, uint8_t suffix, bool create);
rbc_sym   *rbc_array_sym(rbc_ctx *c, const rbf_node *n, uint32_t name, uint8_t suffix, uint32_t ndims, bool create);
void       rbc_call_args(rbc_ctx *c, rbc_sig *sig, const rbf_node *n, uint32_t first, const rbf_node *at);
int32_t    rbc_kval_operand(rbc_ctx *c, rbc_kval k, rbir_type st);
bool       rbc_is_numeric(rb_type bt);
rbc_scope *rbc_new_scope(rbc_ctx *c, bool *global);
void       rbc_check_proc_name(rbc_ctx *c, uint32_t name, const rbf_node *n);
/** A new array symbol in the current procedure's scope, $STATIC with @p bounds, dynamic without. */
rbc_sym   *rbc_new_array(rbc_ctx *c, uint32_t name, rb_type bt, uint32_t width, uint32_t utype, bool as,
                         const int32_t *bounds, uint32_t ndims, const rbf_node *n);
/** Gives a $STATIC array's slot its bounds. */
void       rbc_set_static_bounds(rbc_ctx *c, rbc_sym *s, const int32_t *bounds, uint32_t ndims);
/** The array LBOUND, UBOUND or ERASE names. */
rbc_sym   *rbc_named_array(rbc_ctx *c, const rbf_node *a);

/* parts.c: the statements and functions of the console, files, graphics, sound, errors and events (D326) */
/** Lowers a statement of the other parts; false when it is none of theirs. */
bool rbc_lower_part(rbc_ctx *c, const rbf_node *s);
/** Lowers a built-in function of the other parts into @p out; false when it is none of theirs. */
bool rbc_part_function(rbc_ctx *c, const rbf_node *n, rbc_val *out);
/** A jump to a label of the main module, from any procedure: ON ERROR's, RESUME's, ON event's. */
void rbc_module_label(rbc_ctx *c, const rbf_node *label, uint32_t insn, const rbf_node *at);
/** Resolves the jumps to the main module's labels, once every procedure is lowered. */
void rbc_resolve_module_labels(rbc_ctx *c, rbc_proc *scratch);

/* stmt.c */
void rbc_lower_proc(rbc_ctx *c, rbc_proc *p);
void rbc_finish_proc(rbc_ctx *c, rbc_proc *p);
/** Frees the DEF FN being lowered, if any. */
void rbc_free_deffn(rbc_ctx *c);

#endif