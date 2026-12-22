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
 * @file program.c
 * @brief The program's lines: loading a file into procedures and saving them as QBasic does (D320).
 *
 * Measured on QBasic 1.1 by loading files and saving them: the comment just before a SUB goes with it, a comment
 * after its END SUB goes back to the main module; the procedures are saved in the order of their names, each after a
 * blank line, with a blank line last; each FUNCTION and each SUB called, with CALL or without, get a DECLARE at the
 * top of the main module, whose parameters have their types written out (`b()` is `b!()`, `c` after DEFINT A-Z is
 * `c%`), and a SUB never called gets none. No DEFtype is written before a procedure.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "front/program.h"

static rbf_proc *new_proc(rbf_program *prog, rbf_keyword kind, uint32_t name)
{
    if(prog->nprocs == prog->cap)
    {
        uint32_t   cap  = prog->cap ? prog->cap * 2 : 8;
        rbf_proc **more = realloc(prog->procs, cap * sizeof(rbf_proc *));
        if(!more) return NULL;
        prog->procs = more;
        prog->cap   = cap;
    }
    rbf_proc *proc = calloc(1, sizeof(*proc));
    if(!proc) return NULL;
    proc->name  = name;
    proc->kind  = kind;
    proc->order = prog->made++;
    for(int i = 0; i < 26; i++) proc->deftype[i] = RB_SINGLE;
    prog->procs[prog->nprocs++] = proc;
    return proc;
}

static void free_proc(rbf_proc *proc)
{
    for(uint32_t i = 0; i < proc->nlines; i++) rbf_line_free(proc->lines[i]);
    free(proc->lines);
    free(proc);
}

rbf_program *rbf_program_new(void)
{
    rbf_program *prog = calloc(1, sizeof(*prog));
    if(!prog) return NULL;
    prog->names = rbf_names_new();
    if(!prog->names || !new_proc(prog, RBF_KW_NONE, RBF_NO_NAME))
    {
        rbf_program_free(prog);
        return NULL;
    }
    return prog;
}

void rbf_program_free(rbf_program *prog)
{
    if(!prog) return;
    for(uint32_t i = 0; i < prog->nprocs; i++) free_proc(prog->procs[i]);
    free(prog->procs);
    rbf_names_free(prog->names);
    free(prog);
}

static bool put_line(rbf_proc *proc, uint32_t index, rbf_line *line)
{
    if(proc->nlines == proc->cap)
    {
        uint32_t   cap  = proc->cap ? proc->cap * 2 : 32;
        rbf_line **more = realloc(proc->lines, cap * sizeof(rbf_line *));
        if(!more) return false;
        proc->lines = more;
        proc->cap   = cap;
    }
    memmove(&proc->lines[index + 1], &proc->lines[index], (proc->nlines - index) * sizeof(rbf_line *));
    proc->lines[index] = line;
    proc->nlines++;
    return true;
}

static const rbf_node *first_statement(const rbf_line *line)
{ return line->body && line->body->nkids ? line->body->kids[0] : NULL; }

static bool has_statement(const rbf_line *line, rbf_node_kind kind)
{
    if(!line->body) return false;
    for(uint32_t i = 0; i < line->body->nkids; i++)
        if(line->body->kids[i]->kind == kind) return true;
    return false;
}

static bool is_blank(const rbf_line *line)
{ return line->error == RBF_MSG_NONE && line->label_kind == RBF_LABEL_NONE && line->ntokens == 1; }

/** A line that goes with the SUB after it: blank, comments and DEFtype statements only. */
static bool is_lead(const rbf_line *line)
{
    if(line->error != RBF_MSG_NONE || line->label_kind != RBF_LABEL_NONE || !line->body) return false;
    for(uint32_t i = 0; i < line->body->nkids; i++)
    {
        rbf_node_kind kind = (rbf_node_kind)line->body->kids[i]->kind;
        if(kind != RBF_N_S_REM && kind != RBF_N_S_EMPTY && kind != RBF_N_S_DEFTYPE) return false;
    }
    return true;
}

static void apply_deftypes(uint8_t deftype[26], const rbf_line *line)
{
    if(!line->body) return;
    for(uint32_t i = 0; i < line->body->nkids; i++)
    {
        const rbf_node *s = line->body->kids[i];
        if(s->kind != RBF_N_S_DEFTYPE) continue;
        for(int c = 0; c < 26; c++)
            if(s->num.i & (1 << c)) deftype[c] = s->type;
    }
}

bool rbf_program_load(rbf_program *prog, const char *text, size_t len)
{
    rbf_proc *main = prog->procs[0];
    rbf_proc *cur  = main;
    while(len && (text[len - 1] == 0x1A || text[len - 1] == '\0')) len--;

    for(size_t pos = 0; pos < len;)
    {
        size_t end = pos;
        while(end < len && text[end] != '\n') end++;
        size_t n = end - pos;
        if(n && text[pos + n - 1] == '\r') n--;
        rbf_line *line = rbf_line_parse(prog->names, text + pos, n, cur == main ? 0 : RBF_CTX_PROC);
        pos            = end + 1;
        if(!line) return false;

        const rbf_node *s = first_statement(line);
        if(cur == main && s && (s->kind == RBF_N_S_SUB || s->kind == RBF_N_S_FUNCTION))
        {
            rbf_proc *proc = new_proc(prog, s->kind == RBF_N_S_SUB ? RBF_KW_SUB : RBF_KW_FUNCTION, s->name);
            if(!proc)
            {
                rbf_line_free(line);
                return false;
            }
            // The comments, blank lines and DEFtypes just before the SUB go with it, less the blank lines first.
            uint32_t lead = main->nlines;
            while(lead > 0 && is_lead(main->lines[lead - 1])) lead--;
            for(uint32_t i = 0; i < lead; i++) apply_deftypes(proc->deftype, main->lines[i]);
            uint32_t from = lead;
            while(from < main->nlines && is_blank(main->lines[from])) from++;
            for(uint32_t i = from; i < main->nlines; i++)
            {
                apply_deftypes(proc->deftype, main->lines[i]);
                if(!put_line(proc, proc->nlines, main->lines[i])) return false;
            }
            for(uint32_t i = lead; i < from; i++) rbf_line_free(main->lines[i]);
            main->nlines = lead;
            cur          = proc;
        }
        if(!put_line(cur, cur->nlines, line))
        {
            rbf_line_free(line);
            return false;
        }
        if(cur != main && (has_statement(line, RBF_N_S_END_SUB) || has_statement(line, RBF_N_S_END_FUNCTION)))
            cur = main;
    }
    while(main->nlines && is_blank(main->lines[main->nlines - 1])) rbf_line_free(main->lines[--main->nlines]);
    return true;
}

/* ---- DECLAREs --------------------------------------------------------------------------------------------------- */

static bool uses(const rbf_node *n, uint32_t name, bool function)
{
    if(!n) return false;
    if(function ? (n->kind == RBF_N_VAR && n->name == name) : (n->kind == RBF_N_S_CALL && n->name == name)) return true;
    for(uint32_t i = 0; i < n->nkids; i++)
        if(uses(n->kids[i], name, function)) return true;
    return false;
}

/** True if QBasic declares the procedure: every FUNCTION, and a SUB that a CALL, with or without the word, calls. */
static bool used(const rbf_program *prog, const rbf_proc *proc)
{
    if(proc->kind == RBF_KW_FUNCTION) return true;
    for(uint32_t p = 0; p < prog->nprocs; p++)
        for(uint32_t i = 0; i < prog->procs[p]->nlines; i++)
            if(uses(prog->procs[p]->lines[i]->body, proc->name, proc->kind == RBF_KW_FUNCTION)) return true;
    return false;
}

static bool declared(const rbf_program *prog, const rbf_proc *proc)
{
    const rbf_proc *main = prog->procs[0];
    for(uint32_t i = 0; i < main->nlines; i++)
    {
        const rbf_line *line = main->lines[i];
        if(!line->body) continue;
        for(uint32_t k = 0; k < line->body->nkids; k++)
            if(line->body->kids[k]->kind == RBF_N_S_DECLARE && line->body->kids[k]->name == proc->name) return true;
    }
    return false;
}

static const rbf_node *header(const rbf_proc *proc)
{
    for(uint32_t i = 0; i < proc->nlines; i++)
    {
        const rbf_node *s = first_statement(proc->lines[i]);
        if(s && (s->kind == RBF_N_S_SUB || s->kind == RBF_N_S_FUNCTION)) return s;
    }
    return NULL;
}

typedef struct
{
    char  *s;
    size_t len;
    size_t cap;
    bool   oom;
} text;

static void add(text *t, const char *s, size_t n)
{
    if(t->oom) return;
    if(t->len + n + 1 > t->cap)
    {
        size_t cap = t->cap ? t->cap : 1024;
        while(t->len + n + 1 > cap) cap *= 2;
        char *more = realloc(t->s, cap);
        if(!more)
        {
            t->oom = true;
            return;
        }
        t->s   = more;
        t->cap = cap;
    }
    memcpy(t->s + t->len, s, n);
    t->len += n;
    t->s[t->len] = '\0';
}

static void adds(text *t, const char *s) { add(t, s, strlen(s)); }

static void add_suffix(text *t, uint8_t type)
{
    static const char suffix[] = {0, '%', '&', '!', '#', '$'};
    if(type > RB_TYPE_NONE && type <= RB_STRING) add(t, &suffix[type], 1);
}

static uint8_t letter_type(const rbf_proc *proc, const char *name)
{
    int c = toupper((unsigned char)name[0]);
    return (c >= 'A' && c <= 'Z') ? proc->deftype[c - 'A'] : RB_SINGLE;
}

/** The DECLARE QBasic writes for a procedure: each type written out. */
static void declare_text(const rbf_program *prog, const rbf_proc *proc, const rbf_node *head, text *t)
{
    const char *name = rbf_names_text(prog->names, proc->name);
    adds(t, proc->kind == RBF_KW_SUB ? "DECLARE SUB " : "DECLARE FUNCTION ");
    adds(t, name);
    if(proc->kind == RBF_KW_FUNCTION) add_suffix(t, head->type ? head->type : letter_type(proc, name));
    adds(t, " (");
    for(uint32_t i = 0; i < head->nkids; i++)
    {
        const rbf_node *param = head->kids[i];
        const char     *pname = rbf_names_text(prog->names, param->name);
        if(i) adds(t, ", ");
        if(param->flags & RBF_F_BYVAL) adds(t, "BYVAL ");
        adds(t, pname);
        const rbf_node *as = param->kids[0];
        if(!as) add_suffix(t, param->type ? param->type : letter_type(proc, pname));
        if(param->flags & RBF_F_ARRAY) adds(t, "()");
        if(as)
        {
            static const char *const types[] = {"ANY", "INTEGER", "LONG", "SINGLE", "DOUBLE", "STRING"};
            adds(t, " AS ");
            adds(t, as->type == RB_USER ? rbf_names_text(prog->names, as->name)
                                        : types[as->type <= RB_STRING ? as->type : 0]);
        }
    }
    adds(t, ")");
}

static int by_order(const void *a, const void *b)
{
    const rbf_proc *x = *(rbf_proc *const *)a, *y = *(rbf_proc *const *)b;
    return x->order < y->order ? -1 : x->order > y->order;
}

bool rbf_program_add_declares(rbf_program *prog)
{
    if(prog->nprocs < 2) return true;
    rbf_proc **order = malloc((prog->nprocs - 1) * sizeof(rbf_proc *));
    if(!order) return false;
    memcpy(order, prog->procs + 1, (prog->nprocs - 1) * sizeof(rbf_proc *));
    qsort(order, prog->nprocs - 1, sizeof(rbf_proc *), by_order);
    uint32_t at = 0;
    bool     ok = true;
    for(uint32_t i = 0; ok && i < prog->nprocs - 1; i++)
    {
        const rbf_proc *proc = order[i];
        const rbf_node *head = header(proc);
        if(!head || declared(prog, proc) || !used(prog, proc)) continue;
        text t = {0};
        declare_text(prog, proc, head, &t);
        ok = !t.oom && rbf_program_insert_line(prog, prog->procs[0], at++, t.s, t.len) != NULL;
        free(t.s);
    }
    free(order);
    return ok;
}

/* ---- Saving ----------------------------------------------------------------------------------------------------- */

static int compare_names(const rbf_names *names, const rbf_proc *a, const rbf_proc *b)
{
    const char *x = rbf_names_text(names, a->name), *y = rbf_names_text(names, b->name);
    for(;; x++, y++)
    {
        int cx = toupper((unsigned char)*x), cy = toupper((unsigned char)*y);
        if(cx != cy || !cx) return cx - cy;
    }
}

static void add_lines(text *t, const rbf_program *prog, const rbf_proc *proc)
{
    for(uint32_t i = 0; i < proc->nlines; i++)
    {
        char *s = rbf_line_list_alloc(proc->lines[i], prog->names);
        if(!s)
        {
            t->oom = true;
            return;
        }
        adds(t, s);
        adds(t, "\r\n");
        free(s);
    }
}

char *rbf_program_save(rbf_program *prog, size_t *len)
{
    if(!rbf_program_add_declares(prog)) return NULL;
    text t = {0};
    add_lines(&t, prog, prog->procs[0]);
    if(prog->nprocs > 1)
    {
        rbf_proc **sorted = malloc((prog->nprocs - 1) * sizeof(rbf_proc *));
        if(!sorted)
        {
            free(t.s);
            return NULL;
        }
        memcpy(sorted, prog->procs + 1, (prog->nprocs - 1) * sizeof(rbf_proc *));
        for(uint32_t i = 1; i < prog->nprocs - 1; i++)
            for(uint32_t k = i; k > 0 && compare_names(prog->names, sorted[k - 1], sorted[k]) > 0; k--)
            {
                rbf_proc *swap = sorted[k];
                sorted[k]      = sorted[k - 1];
                sorted[k - 1]  = swap;
            }
        for(uint32_t i = 0; i < prog->nprocs - 1; i++)
        {
            adds(&t, "\r\n");
            add_lines(&t, prog, sorted[i]);
        }
        free(sorted);
    }
    adds(&t, "\r\n");
    if(t.oom)
    {
        free(t.s);
        return NULL;
    }
    *len = t.len;
    return t.s;
}

/* ---- Editing ---------------------------------------------------------------------------------------------------- */

rbf_proc *rbf_program_find(const rbf_program *prog, uint32_t name)
{
    for(uint32_t i = 1; i < prog->nprocs; i++)
        if(prog->procs[i]->name == name) return prog->procs[i];
    return NULL;
}

rbf_proc *rbf_program_add_proc(rbf_program *prog, rbf_keyword kind, uint32_t name)
{
    rbf_proc *proc = new_proc(prog, kind, name);
    if(!proc) return NULL;
    // A new procedure takes the DEFtypes in force at the end of the main module.
    const rbf_proc *main = prog->procs[0];
    for(uint32_t i = 0; i < main->nlines; i++) apply_deftypes(proc->deftype, main->lines[i]);
    return proc;
}

void rbf_program_remove_proc(rbf_program *prog, rbf_proc *proc)
{
    for(uint32_t i = 1; i < prog->nprocs; i++)
        if(prog->procs[i] == proc)
        {
            memmove(&prog->procs[i], &prog->procs[i + 1], (prog->nprocs - i - 1) * sizeof(rbf_proc *));
            prog->nprocs--;
            free_proc(proc);
            return;
        }
}

rbf_line *rbf_program_insert_line(rbf_program *prog, rbf_proc *proc, uint32_t index, const char *text, size_t len)
{
    rbf_line *line = rbf_line_parse(prog->names, text, len, proc == prog->procs[0] ? 0 : RBF_CTX_PROC);
    if(!line) return NULL;
    if(index > proc->nlines) index = proc->nlines;
    if(!put_line(proc, index, line))
    {
        rbf_line_free(line);
        return NULL;
    }
    return line;
}

rbf_line *rbf_program_replace_line(rbf_program *prog, rbf_proc *proc, uint32_t index, const char *text, size_t len)
{
    if(index >= proc->nlines) return rbf_program_insert_line(prog, proc, index, text, len);
    rbf_line *line = rbf_line_parse(prog->names, text, len, proc == prog->procs[0] ? 0 : RBF_CTX_PROC);
    if(!line) return NULL;
    rbf_line_free(proc->lines[index]);
    proc->lines[index] = line;
    return line;
}

void rbf_program_delete_line(rbf_proc *proc, uint32_t index)
{
    if(index >= proc->nlines) return;
    rbf_line_free(proc->lines[index]);
    memmove(&proc->lines[index], &proc->lines[index + 1], (proc->nlines - index - 1) * sizeof(rbf_line *));
    proc->nlines--;
}