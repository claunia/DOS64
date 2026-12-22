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
 * @file cont.c
 * @brief Edit and continue: the edited program compared with the stopped one, and the plan to move the machine (D340).
 */

#include "edit/cont.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define NONE UINT32_MAX

/* What happened to a line. */
enum
{
    LINE_KEPT,
    LINE_CHANGED,
    LINE_GONE,  ///< An old line taken away, or a new line put in
};

/* ---- The snapshot ----------------------------------------------------------------------------------------------- */

void rbe_snapshot_free(rbe_snapshot *s)
{
    for(uint32_t p = 0; p < s->nprocs; p++)
    {
        for(uint32_t l = 0; l < s->procs[p].nlines; l++) free(s->procs[p].lines[l]);

        free(s->procs[p].lines);
    }

    free(s->procs);
    s->procs  = NULL;
    s->nprocs = 0;
}

bool rbe_snapshot_take(rbe_snapshot *s, const rbf_program *prog)
{
    rbe_snapshot_free(s);

    s->procs = calloc(prog->nprocs ? prog->nprocs : 1, sizeof(*s->procs));

    if(!s->procs) return false;

    s->nprocs = prog->nprocs;

    for(uint32_t p = 0; p < prog->nprocs; p++)
    {
        const rbf_proc *proc = prog->procs[p];
        rbe_snap_proc  *sp   = &s->procs[p];

        sp->name  = proc->name;
        sp->kind  = proc->kind;
        sp->lines = calloc(proc->nlines ? proc->nlines : 1, sizeof(*sp->lines));

        if(!sp->lines)
        {
            rbe_snapshot_free(s);
            return false;
        }

        for(uint32_t l = 0; l < proc->nlines; l++, sp->nlines++)
            if(!(sp->lines[l] = rbf_line_list_alloc(proc->lines[l], prog->names)))
            {
                rbe_snapshot_free(s);
                return false;
            }
    }

    return true;
}

/* ---- What a line declares ---------------------------------------------------------------------------------------- */

/** Whether @p piece starts with the keyword @p word. */
static bool starts(const char *piece, size_t len, const char *word)
{
    size_t n = strlen(word);

    return len >= n && !memcmp(piece, word, n) && (len == n || !isalnum((unsigned char)piece[n]));
}

/** Whether a statement, listed, declares something a stopped program cannot take: @p added for a line put in. */
static bool declares_statement(const char *p, size_t len, bool added)
{
    static const char *const words[] = {"CONST",  "DECLARE", "COMMON", "DATA",   "SUB",    "FUNCTION", "DEFINT",
                                        "DEFLNG", "DEFSNG",  "DEFDBL", "DEFSTR", "OPTION", "END DEF"};

    while(len && *p == ' ') p++, len--;

    for(size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++)
        if(starts(p, len, words[i])) return true;

    // DEF FN, not DEF SEG
    if(starts(p, len, "DEF"))
    {
        size_t i = 3;

        while(i < len && p[i] == ' ') i++;

        return i + 1 < len && p[i] == 'F' && p[i + 1] == 'N';
    }

    if(!starts(p, len, "DIM")) return false;

    // A DIM put in without AS takes an array or a variable new to the program, which QBasic lets it go on with.
    if(!added) return true;

    for(size_t i = 0; i + 4 <= len; i++)
        if(!memcmp(p + i, " AS ", 4)) return true;

    return false;
}

/** Whether a line, as listed, has a statement that declares (declares_statement()). */
static bool declares(const char *text, bool added)
{
    const char *p = text;

    // A line number first
    while(isdigit((unsigned char)*p)) p++;

    while(*p)
    {
        const char *start  = p;
        bool        quoted = false;

        while(*p && (quoted || (*p != ':' && *p != '\'')))
        {
            if(*p == '"') quoted = !quoted;

            p++;
        }

        size_t len = (size_t)(p - start);

        while(len && start[0] == ' ') start++, len--;

        if(starts(start, len, "REM")) return false;

        if(declares_statement(start, len, added)) return true;

        if(*p == '\'' || !*p) return false;

        p++;
    }

    return false;
}

/* ---- Lines compared --------------------------------------------------------------------------------------------- */

/** The largest table of the longest common lines; past it, the lines between the same ends are taken as changed. */
#define LCS_MAX 4000000u

/**
 * Compares a procedure's old lines with its new ones: for each old line its new one (kept or changed) and what
 * happened to it, and what happened to each new line. False if out of memory.
 */
static bool compare_lines(char *const *old, uint32_t n, char *const *new, uint32_t m, uint32_t *to, uint8_t *old_state,
                          uint8_t *new_state)
{
    uint32_t head = 0, tail = 0;

    while(head < n && head < m && !strcmp(old[head], new[head])) head++;

    while(tail < n - head && tail < m - head && !strcmp(old[n - 1 - tail], new[m - 1 - tail])) tail++;

    for(uint32_t i = 0; i < n; i++)
    {
        to[i]        = NONE;
        old_state[i] = LINE_GONE;
    }

    for(uint32_t j = 0; j < m; j++) new_state[j] = LINE_GONE;

    for(uint32_t i = 0; i < head; i++)
    {
        to[i]        = i;
        old_state[i] = new_state[i] = LINE_KEPT;
    }

    for(uint32_t k = 0; k < tail; k++)
    {
        to[n - 1 - k]        = m - 1 - k;
        old_state[n - 1 - k] = new_state[m - 1 - k] = LINE_KEPT;
    }

    uint32_t a = n - head - tail, b = m - head - tail;

    // The lines kept between: the longest common lines, when the table fits
    uint32_t *len = NULL;

    if(a && b && (uint64_t)(a + 1) * (b + 1) <= LCS_MAX)
    {
        len = calloc((size_t)(a + 1) * (b + 1), sizeof(*len));

        if(!len) return false;

        for(uint32_t i = a; i-- > 0;)
            for(uint32_t j = b; j-- > 0;)
                len[i * (b + 1) + j] =
                    !strcmp(old[head + i], new[head + j])
                        ? len[(i + 1) * (b + 1) + j + 1] + 1
                        : (len[(i + 1) * (b + 1) + j] > len[i * (b + 1) + j + 1] ? len[(i + 1) * (b + 1) + j]
                                                                                 : len[i * (b + 1) + j + 1]);
    }

    // Walk the table: the lines kept, and between them the old and new lines paired as changed, in order
    uint32_t i = 0, j = 0, gone_i = 0, gone_j = 0;

    for(;;)
    {
        bool end = i == a || j == b || !len;
        bool same =
            !end && !strcmp(old[head + i], new[head + j]) && len[i * (b + 1) + j] == len[(i + 1) * (b + 1) + j + 1] + 1;

        if(!same && !end)
        {
            if(len[(i + 1) * (b + 1) + j] >= len[i * (b + 1) + j + 1])
                i++;
            else
                j++;

            continue;
        }

        uint32_t ei = same ? i : a, ej = same ? j : b;

        for(uint32_t k = 0; gone_i + k < ei && gone_j + k < ej; k++)
        {
            to[head + gone_i + k]        = head + gone_j + k;
            old_state[head + gone_i + k] = LINE_CHANGED;
            new_state[head + gone_j + k] = LINE_CHANGED;
        }

        if(!same) break;

        to[head + i]        = head + j;
        old_state[head + i] = new_state[head + j] = LINE_KEPT;
        gone_i                                    = ++i;
        gone_j                                    = ++j;
    }

    free(len);
    return true;
}

/* ---- Slots ------------------------------------------------------------------------------------------------------ */

/** Whether two user types are the same record. */
static bool same_utype(const rbir_program *a, uint32_t ua, const rbir_program *b, uint32_t ub)
{
    if(ua == UINT32_MAX || ub == UINT32_MAX) return ua == ub;

    if(ua >= a->nutypes || ub >= b->nutypes) return false;

    const rbir_utype *x = &a->utypes[ua], *y = &b->utypes[ub];

    if(x->name != y->name || x->size != y->size || x->nelements != y->nelements) return false;

    for(uint32_t i = 0; i < x->nelements; i++)
    {
        const rbir_element *e = &x->elements[i], *f = &y->elements[i];

        if(e->name != f->name || e->offset != f->offset || e->type != f->type || e->size != f->size ||
           !same_utype(a, e->utype, b, f->utype))
            return false;
    }

    return true;
}

/** Whether two slots name the same variable: its name, its suffix, and whether it is an array. */
static bool same_name(const rbir_slot *a, const rbir_slot *b)
{ return a->name == b->name && a->btype == b->btype && (a->type == RBIR_ARR) == (b->type == RBIR_ARR); }

/** Whether a variable kept the same storage. */
static bool same_storage(const rbir_program *pa, const rbir_slot *a, const rbir_program *pb, const rbir_slot *b)
{
    if(a->type != b->type || a->etype != b->etype || a->size != b->size || a->flags != b->flags ||
       a->ndims != b->ndims || !same_utype(pa, a->utype, pb, b->utype))
        return false;

    if(!(a->flags & RBIR_SF_STATIC)) return true;

    for(uint32_t i = 0; i < 2u * a->ndims; i++)
        if(pa->bounds[a->bounds + i] != pb->bounds[b->bounds + i]) return false;

    return true;
}

/**
 * Maps the named slots of a new table to the old one's: the k-th of a name to the k-th. False when a variable kept
 * changed its storage.
 */
static bool map_named(const rbir_program *po, const rbir_slot *old, uint32_t n, const rbir_program *pn,
                      const rbir_slot *new, uint32_t m, uint32_t *map, uint8_t *taken)
{
    for(uint32_t j = 0; j < m; j++)
    {
        if(new[j].name == UINT32_MAX || (new[j].flags &(RBIR_SF_PARAM | RBIR_SF_RESULT))) continue;

        for(uint32_t o = 0; o < n; o++)
        {
            if(taken[o] || old[o].name == UINT32_MAX || (old[o].flags & (RBIR_SF_PARAM | RBIR_SF_RESULT)) ||
               !same_name(&old[o], &new[j]))
                continue;

            if(!same_storage(po, &old[o], pn, &new[j])) return false;

            map[j]   = o;
            taken[o] = 1;
            break;
        }
    }

    return true;
}

/** Whether an instruction writes its operand a: the instructions that compute into a slot. */
static bool writes_a(const rbir_insn *in)
{
    switch(in->op)
    {
        case RBIR_MOV:
        case RBIR_LDK:
        case RBIR_BIN:
        case RBIR_NEG:
        case RBIR_NOT:
        case RBIR_MATH:
        case RBIR_RT:
        case RBIR_READ:
            return in->a != RBIR_NO_OP;
        default:
            return false;
    }
}

/** The end of the statement whose STMT is at @p insn: the next STMT, or the end of the code. */
static uint32_t statement_end(const rbir_proc *p, uint32_t insn)
{
    uint32_t e = insn + 1;

    while(e < p->ncode && p->code[e].op != RBIR_STMT) e++;

    return e;
}

/**
 * The hidden slots (a FOR's limit and step, SELECT CASE's value) statement @p s writes, in order, @p global ones or
 * the procedure's: up to @p max of them in @p out. Their number.
 */
static uint32_t hidden_written(const rbir_program *ir, uint32_t s, bool global, uint32_t *out, uint32_t max)
{
    const rbir_stmt *st     = &ir->stmts[s];
    const rbir_proc *p      = ir->procs[st->irproc];
    const rbir_slot *slots  = global ? ir->globals : p->slots;
    uint32_t         nslots = global ? ir->nglobals : p->nslots, n = 0;

    for(uint32_t i = st->insn, e = statement_end(p, st->insn); i < e; i++)
    {
        const rbir_insn *in = &p->code[i];

        if(!writes_a(in) || (in->a & RBIR_INDIRECT) || !(in->a & RBIR_GLOBAL) != !global) continue;

        uint32_t slot = (uint32_t)in->a & RBIR_SLOT_MASK;

        if(slot >= nslots || !(slots[slot].flags & RBIR_SF_HIDDEN)) continue;

        bool seen = false;

        for(uint32_t k = 0; k < n; k++) seen = seen || out[k] == slot;

        if(!seen && n < max) out[n++] = slot;
    }

    return n;
}

static bool same_code(const rbir_program *a, uint32_t sa, const rbir_program *b, uint32_t sb);

/**
 * Maps the temporaries of new IR procedure @p np that the statements kept give a procedure (by value, to its ARGs) or
 * take its result in (a CALL's c), as a procedure called from them may be running: by their places in the code.
 */
static void map_temps(const rbe_plan *plan, uint32_t np, uint32_t *map, uint32_t nslots, const rbir_slot *old_slots,
                      uint32_t old_n)
{
    const rbir_program *old = plan->old, *ir = plan->ir;

    for(uint32_t s = 0; s < old->nstmts; s++)
    {
        if(plan->state[s] != LINE_KEPT || ir->stmts[plan->stmts[s]].irproc != np ||
           !same_code(old, s, ir, plan->stmts[s]))
            continue;

        const rbir_proc *pa = old->procs[old->stmts[s].irproc], *pb = ir->procs[np];
        uint32_t         ia = old->stmts[s].insn, ib = ir->stmts[plan->stmts[s]].insn;

        for(uint32_t k = 0, e = statement_end(pa, ia) - ia; k < e; k++)
        {
            const rbir_insn *x = &pa->code[ia + k], *y = &pb->code[ib + k];
            int32_t          a = x->op == RBIR_ARG ? x->a : x->op == RBIR_CALL ? x->c : RBIR_NO_OP;
            int32_t          b = y->op == RBIR_ARG ? y->a : y->op == RBIR_CALL ? y->c : RBIR_NO_OP;

            if(a == RBIR_NO_OP || b == RBIR_NO_OP || (a & RBIR_GLOBAL) || (b & RBIR_GLOBAL)) continue;

            uint32_t oa = (uint32_t)a & RBIR_SLOT_MASK, nb = (uint32_t)b & RBIR_SLOT_MASK;

            if(oa < old_n && nb < nslots && (old_slots[oa].flags & RBIR_SF_TEMP) && map[nb] == NONE) map[nb] = oa;
        }
    }
}

#define HIDDEN_MAX 16

/** Maps the hidden slots of new IR procedure @p np (or the globals, @p np NONE) by the statements that write them. */
static void map_hidden(const rbe_plan *plan, uint32_t np, uint32_t *map)
{
    const rbir_program *old = plan->old, *ir = plan->ir;
    bool                global = np == NONE;

    for(uint32_t s = 0; s < old->nstmts; s++)
    {
        uint32_t ns = plan->state[s] == LINE_KEPT      ? plan->stmts[s]
                      : plan->state[s] == LINE_CHANGED ? plan->pair[s]
                                                       : NONE;

        if(ns == NONE || (!global && ir->stmts[ns].irproc != np)) continue;

        uint32_t a[HIDDEN_MAX], b[HIDDEN_MAX];
        uint32_t na = hidden_written(old, s, global, a, HIDDEN_MAX), nb = hidden_written(ir, ns, global, b, HIDDEN_MAX);

        for(uint32_t k = 0; k < na && k < nb; k++)
            if(map[b[k]] == NONE) map[b[k]] = a[k];
    }
}

/* ---- The plan --------------------------------------------------------------------------------------------------- */

void rbe_plan_free(rbe_plan *plan)
{
    if(plan->slots)
        for(uint32_t p = 0; plan->ir && p < plan->ir->nprocs; p++) free(plan->slots[p]);

    if(plan->by_insn)
        for(uint32_t p = 0; plan->old && p < plan->old->nprocs; p++) free(plan->by_insn[p]);

    free(plan->slots);
    free(plan->by_insn);
    free(plan->nby_insn);
    free(plan->procs);
    free(plan->globals);
    free(plan->stmts);
    free(plan->first);
    free(plan->pair);
    free(plan->state);
    memset(plan, 0, sizeof(*plan));
}

/** The statement of old IR procedure @p proc whose code holds instruction @p pc: its place in by_insn, or NONE. */
static uint32_t containing(const rbe_plan *plan, uint32_t proc, uint32_t pc)
{
    uint32_t at = NONE;

    for(uint32_t i = 0; i < plan->nby_insn[proc]; i++)
    {
        if(plan->old->stmts[plan->by_insn[proc][i]].insn > pc) break;

        at = i;
    }

    return at;
}

/** Whether two statements' code is the same but for the slots and places it names. */
static bool same_code(const rbir_program *a, uint32_t sa, const rbir_program *b, uint32_t sb)
{
    const rbir_proc *pa = a->procs[a->stmts[sa].irproc], *pb = b->procs[b->stmts[sb].irproc];
    uint32_t         ia = a->stmts[sa].insn, ib = b->stmts[sb].insn;
    uint32_t         ea = statement_end(pa, ia), eb = statement_end(pb, ib);

    if(ea - ia != eb - ib) return false;

    for(uint32_t k = 0; k < ea - ia; k++)
    {
        const rbir_insn *x = &pa->code[ia + k], *y = &pb->code[ib + k];

        if(x->op != y->op || x->t != y->t || x->t2 != y->t2 || x->x != y->x) return false;
    }

    return true;
}

static bool plan_stmt(void *ctx, uint32_t stmt, uint32_t *out)
{
    const rbe_plan *plan = ctx;

    if(stmt >= plan->old->nstmts || plan->state[stmt] != LINE_KEPT) return false;

    *out = plan->stmts[stmt];
    return true;
}

static bool plan_pc(void *ctx, uint32_t proc, uint32_t pc, uint32_t current, uint32_t *new_pc, uint32_t *new_stmt)
{
    const rbe_plan *plan = ctx;

    if(proc >= plan->old->nprocs || plan->procs[proc] == NONE) return false;

    bool     after = current == RBI_REMAP_AFTER;
    uint32_t at    = containing(plan, proc, after && pc ? pc - 1 : pc);

    if(after) current = NONE;

    // The machine's place is in its statement's code, or just after it (STOP)
    if(current != NONE)
        for(uint32_t i = 0; i < plan->nby_insn[proc]; i++)
            if(plan->by_insn[proc][i] == current) at = i;

    if(at == NONE)
    {
        // Before the procedure's first statement: where a machine starts
        if(current == NONE) return false;

        for(uint32_t s = 0; s < plan->ir->nstmts; s++)
            if(plan->ir->stmts[s].irproc == plan->procs[proc])
            {
                *new_pc   = pc;
                *new_stmt = s;
                return true;
            }

        return false;
    }

    uint32_t s      = plan->by_insn[proc][at];
    uint32_t offset = pc - plan->old->stmts[s].insn;

    if(plan->state[s] == LINE_KEPT && (offset == 0 || same_code(plan->old, s, plan->ir, plan->stmts[s])))
    {
        *new_stmt = plan->stmts[s];
        *new_pc   = plan->ir->stmts[*new_stmt].insn + offset;
        return true;
    }

    if(current == NONE) return false;

    // The program goes on at the start of its line changed, or at the statement after the one taken away.
    for(uint32_t i = at; i < plan->nby_insn[proc]; i++)
    {
        uint32_t t = plan->by_insn[proc][i];
        uint32_t n = plan->state[t] == LINE_KEPT      ? plan->stmts[t]
                     : plan->state[t] == LINE_CHANGED ? plan->first[t]
                                                      : NONE;

        if(n == NONE) continue;

        *new_stmt = n;
        *new_pc   = plan->ir->stmts[n].insn;
        return true;
    }

    return false;
}

/** The new statement @p k places after @p first among those of the same line (next[]). */
static uint32_t nth(const uint32_t *next, uint32_t first, uint32_t k)
{
    while(first != NONE && k--) first = next[first];

    return first;
}

rbe_cont_status rbe_cont_plan(rbe_plan *plan, const rbe_snapshot *snap, const rbir_program *old,
                              const rbf_program *prog, const rbir_program *ir)
{
    memset(plan, 0, sizeof(*plan));
    plan->old = old;
    plan->ir  = ir;

    rbe_cont_status status = RBE_CONT_NO_MEMORY;
    uint32_t        np = prog->nprocs, nl_max = 0;
    uint32_t       *src = NULL, **to = NULL, **new_first = NULL, *next = NULL, *ordinal = NULL;
    uint8_t       **old_state = NULL, **new_state = NULL, *taken = NULL;
    char          **texts  = NULL;
    uint32_t        ntexts = 0;

    // The source procedures by their names: one made or gone is a restart
    if(snap->nprocs != np) return RBE_CONT_RESTART;

    src       = calloc(np, sizeof(*src));
    to        = calloc(np, sizeof(*to));
    old_state = calloc(np, sizeof(*old_state));
    new_state = calloc(np, sizeof(*new_state));
    new_first = calloc(np, sizeof(*new_first));

    if(!src || !to || !old_state || !new_state || !new_first) goto out;

    for(uint32_t i = 0; i < np; i++)
    {
        src[i] = NONE;

        for(uint32_t j = 0; j < np && src[i] == NONE; j++)
            if(prog->procs[j]->name == snap->procs[i].name && prog->procs[j]->kind == snap->procs[i].kind) src[i] = j;

        if(src[i] == NONE)
        {
            status = RBE_CONT_RESTART;
            goto out;
        }
    }

    // Each procedure's lines compared, and what the lines changed, put in or taken away declare
    for(uint32_t i = 0; i < np; i++)
    {
        const rbe_snap_proc *sp   = &snap->procs[i];
        const rbf_proc      *proc = prog->procs[src[i]];

        texts        = calloc(proc->nlines ? proc->nlines : 1, sizeof(*texts));
        to[i]        = calloc(sp->nlines ? sp->nlines : 1, sizeof(**to));
        old_state[i] = calloc(sp->nlines ? sp->nlines : 1, 1);
        new_state[i] = calloc(proc->nlines ? proc->nlines : 1, 1);
        new_first[i] = malloc((proc->nlines ? proc->nlines : 1) * sizeof(**new_first));

        if(!texts || !to[i] || !old_state[i] || !new_state[i] || !new_first[i]) goto out;

        for(uint32_t l = 0; l < proc->nlines; l++)
        {
            new_first[i][l] = NONE;

            if(!(texts[l] = rbf_line_list_alloc(proc->lines[l], prog->names))) goto out;

            ntexts = l + 1;
        }

        if(!compare_lines(sp->lines, sp->nlines, texts, proc->nlines, to[i], old_state[i], new_state[i])) goto out;

        bool restart = false;

        for(uint32_t l = 0; l < sp->nlines && !restart; l++)
            if(old_state[i][l] == LINE_CHANGED)
                restart = declares(sp->lines[l], false) || declares(texts[to[i][l]], false);
            else if(old_state[i][l] == LINE_GONE)
                restart = declares(sp->lines[l], false);

        for(uint32_t l = 0; l < proc->nlines && !restart; l++)
            if(new_state[i][l] == LINE_GONE) restart = declares(texts[l], true);

        for(uint32_t l = 0; l < ntexts; l++) free(texts[l]);

        free(texts);
        texts  = NULL;
        ntexts = 0;

        if(sp->nlines > nl_max) nl_max = sp->nlines;

        if(restart)
        {
            status = RBE_CONT_RESTART;
            goto out;
        }
    }

    // The IR's procedures by their kinds and names; their parameters and results must agree
    plan->procs = malloc((old->nprocs ? old->nprocs : 1) * sizeof(*plan->procs));

    if(!plan->procs) goto out;

    for(uint32_t p = 0; p < old->nprocs; p++)
    {
        const rbir_proc *a = old->procs[p];

        plan->procs[p] = NONE;

        for(uint32_t q = 0; q < ir->nprocs && plan->procs[p] == NONE; q++)
        {
            const rbir_proc *b = ir->procs[q];

            if(a->kind != b->kind || a->name != b->name) continue;

            if(a->nparams != b->nparams || a->rtype != b->rtype ||
               (a->result == UINT32_MAX) != (b->result == UINT32_MAX))
            {
                status = RBE_CONT_RESTART;
                goto out;
            }

            for(uint32_t k = 0; k < a->nparams; k++)
                if(!same_storage(old, &a->slots[k], ir, &b->slots[k]))
                {
                    status = RBE_CONT_RESTART;
                    goto out;
                }

            plan->procs[p] = q;
        }
    }

    // The new statements of each line, in order
    next = malloc((ir->nstmts ? ir->nstmts : 1) * sizeof(*next));

    if(!next) goto out;

    for(uint32_t s = ir->nstmts; s-- > 0;)
    {
        const rbir_stmt *st = &ir->stmts[s];
        uint32_t         i  = NONE;

        next[s] = NONE;

        for(uint32_t k = 0; k < np && i == NONE; k++)
            if(src[k] == st->proc) i = k;

        if(i == NONE || st->line >= prog->procs[st->proc]->nlines) continue;

        next[s]                = new_first[i][st->line];
        new_first[i][st->line] = s;
    }

    // Each old statement: the new one in its place
    uint32_t n = old->nstmts ? old->nstmts : 1;

    plan->stmts = malloc(n * sizeof(*plan->stmts));
    plan->first = malloc(n * sizeof(*plan->first));
    plan->pair  = malloc(n * sizeof(*plan->pair));
    plan->state = malloc(n);
    ordinal     = calloc((size_t)np * (nl_max ? nl_max : 1), sizeof(*ordinal));

    if(!plan->stmts || !plan->first || !plan->pair || !plan->state || !ordinal) goto out;

    for(uint32_t s = 0; s < old->nstmts; s++)
    {
        const rbir_stmt *st = &old->stmts[s];

        plan->stmts[s] = plan->first[s] = plan->pair[s] = NONE;
        plan->state[s]                                  = LINE_GONE;

        if(st->proc >= np || st->line >= snap->procs[st->proc].nlines) continue;

        uint32_t i = st->proc, k = ordinal[(size_t)i * nl_max + st->line]++;
        uint32_t line = to[i][st->line], want = plan->procs[st->irproc];

        if(old_state[i][st->line] == LINE_GONE || want == NONE) continue;

        uint32_t ns = nth(next, new_first[i][line], k);

        if(old_state[i][st->line] == LINE_KEPT && ns != NONE && ir->stmts[ns].irproc == want)
        {
            plan->state[s] = LINE_KEPT;
            plan->stmts[s] = ns;
            continue;
        }

        plan->state[s] = LINE_CHANGED;
        plan->pair[s]  = ns != NONE && ir->stmts[ns].irproc == want ? ns : NONE;

        for(uint32_t f = new_first[i][line]; f != NONE && plan->first[s] == NONE; f = next[f])
            if(ir->stmts[f].irproc == want) plan->first[s] = f;
    }

    // Each old IR procedure's statements in the order of their code
    plan->by_insn  = calloc(old->nprocs ? old->nprocs : 1, sizeof(*plan->by_insn));
    plan->nby_insn = calloc(old->nprocs ? old->nprocs : 1, sizeof(*plan->nby_insn));

    if(!plan->by_insn || !plan->nby_insn) goto out;

    for(uint32_t p = 0; p < old->nprocs; p++)
    {
        plan->by_insn[p] = malloc(n * sizeof(**plan->by_insn));

        if(!plan->by_insn[p]) goto out;

        for(uint32_t s = 0; s < old->nstmts; s++)
        {
            if(old->stmts[s].irproc != p) continue;

            uint32_t k = plan->nby_insn[p]++;

            while(k && old->stmts[plan->by_insn[p][k - 1]].insn > old->stmts[s].insn)
            {
                plan->by_insn[p][k] = plan->by_insn[p][k - 1];
                k--;
            }

            plan->by_insn[p][k] = s;
        }
    }

    // The variables, by their names; the hidden slots, by the statements that set them
    uint32_t most = old->nglobals;

    for(uint32_t p = 0; p < old->nprocs; p++)
        if(old->procs[p]->nslots > most) most = old->procs[p]->nslots;

    taken         = calloc(most ? most : 1, 1);
    plan->globals = malloc((ir->nglobals ? ir->nglobals : 1) * sizeof(*plan->globals));
    plan->slots   = calloc(ir->nprocs ? ir->nprocs : 1, sizeof(*plan->slots));

    if(!taken || !plan->globals || !plan->slots) goto out;

    for(uint32_t j = 0; j < ir->nglobals; j++) plan->globals[j] = NONE;

    status = RBE_CONT_RESTART;

    if(!map_named(old, old->globals, old->nglobals, ir, ir->globals, ir->nglobals, plan->globals, taken)) goto out;

    map_hidden(plan, NONE, plan->globals);

    for(uint32_t q = 0; q < ir->nprocs; q++)
    {
        const rbir_proc *b = ir->procs[q];

        status         = RBE_CONT_NO_MEMORY;
        plan->slots[q] = malloc((b->nslots ? b->nslots : 1) * sizeof(**plan->slots));

        if(!plan->slots[q]) goto out;

        for(uint32_t j = 0; j < b->nslots; j++) plan->slots[q][j] = NONE;

        uint32_t p = NONE;

        for(uint32_t k = 0; k < old->nprocs && p == NONE; k++)
            if(plan->procs[k] == q) p = k;

        if(p == NONE) continue;

        const rbir_proc *a = old->procs[p];

        for(uint32_t k = 0; k < a->nparams; k++) plan->slots[q][k] = k;

        if(a->result != UINT32_MAX && b->result < b->nslots) plan->slots[q][b->result] = a->result;

        memset(taken, 0, most ? most : 1);
        status = RBE_CONT_RESTART;

        if(!map_named(old, a->slots, a->nslots, ir, b->slots, b->nslots, plan->slots[q], taken)) goto out;

        map_hidden(plan, q, plan->slots[q]);
        map_temps(plan, q, plan->slots[q], b->nslots, a->slots, a->nslots);
    }

    plan->remap = (rbi_remap){
        .procs   = plan->procs,
        .globals = plan->globals,
        .slots   = (const uint32_t *const *)plan->slots,
        .pc      = plan_pc,
        .stmt    = plan_stmt,
        .ctx     = plan,
    };
    status = RBE_CONT_OK;

out:
    for(uint32_t i = 0; i < np; i++)
    {
        if(to) free(to[i]);

        if(old_state) free(old_state[i]);

        if(new_state) free(new_state[i]);

        if(new_first) free(new_first[i]);
    }

    free(src);
    free(to);
    free(old_state);
    free(new_state);
    free(new_first);
    free(next);
    free(ordinal);
    free(taken);

    for(uint32_t l = 0; texts && l < ntexts; l++) free(texts[l]);

    free(texts);

    if(status != RBE_CONT_OK) rbe_plan_free(plan);

    return status;
}