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
 * @file edit.c
 * @brief A view of a procedure: its cursor, the line being typed and when it is checked, as QBasic's editor (D330).
 *
 * The cursor's line is loaded as text when it is first typed on, and committed when the cursor leaves it: parsed, put
 * in the program in place of the old line, and listed again. Lines with errors are kept as typed, as QBasic keeps
 * them, and say so at once. A SUB or FUNCTION line typed anywhere but on its procedure's own header makes the
 * procedure, its END line and an empty line between, and leaves the view it was typed in.
 */

#include "edit/edit.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void rbe_view_init(rbe_view *v, rbe_doc *doc, rbf_proc *proc)
{
    memset(v, 0, sizeof(*v));
    v->doc  = doc;
    v->proc = proc;
}

uint32_t rbe_lines(const rbe_view *v) { return v->proc->nlines + 1; }

static bool is_typed(const rbe_view *v, uint32_t line) { return v->loaded && line == v->cursor.line; }

size_t rbe_line_text(const rbe_view *v, uint32_t line, char *buf, size_t size)
{
    if(is_typed(v, line))
    {
        if(size) snprintf(buf, size, "%s", v->text);

        return v->len;
    }

    if(line >= v->proc->nlines)
    {
        if(size) buf[0] = '\0';

        return 0;
    }

    return rbf_line_list(v->proc->lines[line], v->doc->prog->names, buf, size);
}

const rbf_line *rbe_line(const rbe_view *v, uint32_t line)
{
    if(line >= v->proc->nlines || (is_typed(v, line) && v->changed)) return NULL;

    return v->proc->lines[line];
}

static const rbf_node *first_statement(const rbf_line *line)
{
    if(!line || !line->body || !line->body->nkids) return NULL;

    return line->body->kids[0];
}

uint32_t rbe_header(const rbf_proc *proc)
{
    if(proc->kind == RBF_KW_NONE) return UINT32_MAX;

    for(uint32_t i = 0; i < proc->nlines; i++)
    {
        const rbf_node *s = first_statement(proc->lines[i]);

        if(s && (s->kind == RBF_N_S_SUB || s->kind == RBF_N_S_FUNCTION)) return i;
    }

    return UINT32_MAX;
}

/* ---- The journal (D340) ----------------------------------------------------------------------------------------- */

void rbe_journal_clear(rbe_journal *j)
{
    for(uint32_t i = 0; i < j->n; i++) free(j->changes[i].text);

    j->n    = 0;
    j->lost = false;
}

void rbe_journal_free(rbe_journal *j)
{
    rbe_journal_clear(j);
    free(j->changes);
    memset(j, 0, sizeof(*j));
}

/** Notes a change in the document's journal, if it has one: @p old is the line as it was, for its text. */
static void note(rbe_doc *d, uint8_t kind, rbf_proc *proc, uint32_t index, const rbf_line *old)
{
    rbe_journal *j = d->journal;

    if(!j || j->lost) return;

    if(j->n == j->cap)
    {
        uint32_t    cap     = j->cap ? j->cap * 2 : 16;
        rbe_change *changes = realloc(j->changes, cap * sizeof(*changes));

        if(!changes)
        {
            j->lost = true;
            return;
        }

        j->changes = changes;
        j->cap     = cap;
    }

    char *text = old ? rbf_line_list_alloc(old, d->prog->names) : NULL;

    if(old && !text)
    {
        j->lost = true;
        return;
    }

    j->changes[j->n++] = (rbe_change){kind, proc, index, text};
}

/** Takes the last note back when the change it noted failed. */
static void unnote(rbe_doc *d)
{
    if(d->journal && !d->journal->lost && d->journal->n) free(d->journal->changes[--d->journal->n].text);
}

static rbf_line *ins(rbe_view *v, rbf_proc *proc, uint32_t index, const char *text, size_t len)
{
    rbf_line *line = rbf_program_insert_line(v->doc->prog, proc, index, text, len);

    if(line) note(v->doc, RBE_CHANGE_INSERT, proc, index, NULL);

    return line;
}

rbf_line *rbe_doc_replace_line(rbe_doc *doc, rbf_proc *proc, uint32_t index, const char *text, size_t len)
{
    note(doc, RBE_CHANGE_REPLACE, proc, index, index < proc->nlines ? proc->lines[index] : NULL);

    rbf_line *line = rbf_program_replace_line(doc->prog, proc, index, text, len);

    if(!line) unnote(doc);

    return line;
}

static rbf_line *rep(rbe_view *v, rbf_proc *proc, uint32_t index, const char *text, size_t len)
{ return rbe_doc_replace_line(v->doc, proc, index, text, len); }

static void del(rbe_view *v, rbf_proc *proc, uint32_t index)
{
    if(index >= proc->nlines) return;

    note(v->doc, RBE_CHANGE_DELETE, proc, index, proc->lines[index]);
    rbf_program_delete_line(proc, index);
}

static rbf_proc *add_proc(rbe_view *v, rbf_keyword kind, uint32_t name)
{
    rbf_proc *proc = rbf_program_add_proc(v->doc->prog, kind, name);

    if(proc) note(v->doc, RBE_CHANGE_PROC, proc, 0, NULL);

    return proc;
}

bool rbe_journal_undo(rbe_doc *doc)
{
    rbe_journal *j = doc->journal;

    if(!j) return false;

    bool ok = !j->lost;

    for(uint32_t i = j->n; ok && i-- > 0;)
    {
        const rbe_change *c    = &j->changes[i];
        const char       *text = c->text ? c->text : "";

        switch(c->kind)
        {
            case RBE_CHANGE_INSERT:
                if(c->index < c->proc->nlines) rbf_program_delete_line(c->proc, c->index);
                break;
            case RBE_CHANGE_REPLACE:
                ok = c->index < c->proc->nlines &&
                     rbf_program_replace_line(doc->prog, c->proc, c->index, text, strlen(text)) != NULL;
                break;
            case RBE_CHANGE_DELETE:
                ok = rbf_program_insert_line(doc->prog, c->proc, c->index, text, strlen(text)) != NULL;
                break;
            default:
                rbf_program_remove_proc(doc->prog, c->proc);
                break;
        }
    }

    rbe_journal_clear(j);
    doc->generation++;
    return ok;
}

static void changed(rbe_view *v)
{
    v->doc->modified = true;
    v->doc->generation++;
}

/** Loads the cursor's line as text, to be typed on. */
static void load(rbe_view *v)
{
    if(v->loaded) return;

    char   buf[RBE_LINE_MAX * 2 + 2];
    size_t n = rbe_line_text(v, v->cursor.line, buf, sizeof(buf));

    if(n > RBE_LINE_MAX) n = RBE_LINE_MAX;

    memcpy(v->text, buf, n);
    v->text[n] = '\0';
    v->len     = (uint32_t)n;
    v->loaded  = true;
    v->changed = false;
}

/** Replaces the loaded text with @p len bytes of @p text. */
static void set_text(rbe_view *v, const char *text, size_t len)
{
    if(len > RBE_LINE_MAX) len = RBE_LINE_MAX;

    memmove(v->text, text, len);
    v->text[len] = '\0';
    v->len       = (uint32_t)len;
    v->loaded    = true;
    v->changed   = true;
}

/** Pads the loaded text with blanks up to the cursor, which may stand past its end. False when it cannot. */
static bool pad(rbe_view *v)
{
    if(v->cursor.col > RBE_LINE_MAX) return false;

    while(v->len < v->cursor.col) v->text[v->len++] = ' ';

    v->text[v->len] = '\0';
    return true;
}

/* ---- Checking a line -------------------------------------------------------------------------------------------- */

static rbe_result result(rbe_status status) { return (rbe_result){status, NULL, 0, NULL}; }

/** The line just put at @p index of the view's procedure makes a procedure: its lines, and the line taken away. */
static rbe_result make_proc(rbe_view *v, uint32_t index, const rbf_node *head)
{
    rbf_program *prog = v->doc->prog;
    rbe_result   r    = result(RBE_NEW_PROC);

    if(rbf_program_find(prog, head->name))
    {
        r.status  = RBE_DUPLICATE;
        r.message = "Duplicate definition";
        return r;
    }

    bool      sub  = head->kind == RBF_N_S_SUB;
    rbf_proc *proc = add_proc(v, sub ? RBF_KW_SUB : RBF_KW_FUNCTION, head->name);
    char      text[RBE_LINE_MAX * 2 + 2];
    size_t    n = rbf_line_list(v->proc->lines[index], prog->names, text, sizeof(text));

    if(!proc || !ins(v, proc, 0, text, n) || !ins(v, proc, 1, "", 0) ||
       !ins(v, proc, 2, sub ? "END SUB" : "END FUNCTION", sub ? 7 : 12))
        return result(RBE_NO_MEMORY);

    del(v, v->proc, index);
    v->loaded = false;
    r.proc    = proc;
    return r;
}

rbe_result rbe_commit(rbe_view *v)
{
    if(!v->loaded || !v->changed) return result(RBE_OK);

    uint32_t index  = v->cursor.line;
    uint32_t header = rbe_header(v->proc);
    bool     past   = index >= v->proc->nlines;

    // Blanks typed after the last character are not kept, as QBasic keeps none.
    while(v->len && v->text[v->len - 1] == ' ') v->text[--v->len] = '\0';

    v->changed = false;

    // The empty line after the program's last stays empty.
    if(past && !v->len) return result(RBE_OK);

    rbf_line *line = past ? ins(v, v->proc, index, v->text, v->len) : rep(v, v->proc, index, v->text, v->len);

    if(!line) return result(RBE_NO_MEMORY);

    changed(v);

    if(line->error != RBF_MSG_NONE)
    {
        rbe_result r = result(RBE_ERROR);

        r.message = rbf_msg_text(line->error);
        r.col     = line->error_col;
        return r;
    }

    v->loaded = false;

    const rbf_node *s = first_statement(line);

    if(s && (s->kind == RBF_N_S_SUB || s->kind == RBF_N_S_FUNCTION) && index != header) return make_proc(v, index, s);

    return result(RBE_OK);
}

rbe_result rbe_goto(rbe_view *v, uint32_t line, uint32_t col)
{
    if(col > RBE_LINE_MAX) col = RBE_LINE_MAX;

    if(line != v->cursor.line)
    {
        rbe_result r = rbe_commit(v);

        if(r.status == RBE_ERROR)
        {
            v->cursor.col = r.col;
            return r;
        }

        if(r.status == RBE_NEW_PROC || r.status == RBE_NO_MEMORY) return r;

        if(line >= rbe_lines(v)) line = rbe_lines(v) - 1;

        v->cursor.line = line;
        v->loaded      = false;
        v->changed     = false;
        v->cursor.col  = col;
        return r;
    }

    v->cursor.col = col;
    return result(RBE_OK);
}

uint32_t rbe_first_column(const rbe_view *v, uint32_t line)
{
    char   buf[RBE_LINE_MAX * 2 + 2];
    size_t n = rbe_line_text(v, line, buf, sizeof(buf)), i = 0;

    while(i < n && buf[i] == ' ') i++;

    return i == n ? 0 : (uint32_t)i;
}

/* ---- Typing ----------------------------------------------------------------------------------------------------- */

bool rbe_type(rbe_view *v, char c, bool overtype)
{
    load(v);

    if(!pad(v)) return false;

    uint32_t col = v->cursor.col;

    if(overtype && col < v->len)
        v->text[col] = c;
    else
    {
        if(v->len >= RBE_LINE_MAX) return false;

        memmove(v->text + col + 1, v->text + col, v->len - col + 1);
        v->text[col] = c;
        v->len++;
    }

    v->cursor.col++;
    v->want    = v->cursor.col;
    v->changed = true;
    return true;
}

bool rbe_type_text(rbe_view *v, const char *text, size_t len)
{
    for(size_t i = 0; i < len; i++)
        if(!rbe_type(v, text[i] == '\t' ? ' ' : text[i], false)) return false;

    return true;
}

/** Joins line @p line + 1 to the end of line @p line, the text loaded on @p line with the cursor at @p col. */
static void join(rbe_view *v, uint32_t line, uint32_t col, const char *first, size_t first_len)
{
    char   next[RBE_LINE_MAX * 2 + 2], both[RBE_LINE_MAX * 4 + 4];
    size_t n = rbe_line_text(v, line + 1, next, sizeof(next));

    if(first_len + n > RBE_LINE_MAX) return;

    memcpy(both, first, first_len);
    memcpy(both + first_len, next, n);

    if(line + 1 < v->proc->nlines)
    {
        del(v, v->proc, line + 1);
        changed(v);
    }

    v->cursor.line = line;
    v->cursor.col  = col;
    set_text(v, both, first_len + n);
}

void rbe_backspace(rbe_view *v)
{
    load(v);

    if(v->cursor.col > 0)
    {
        uint32_t col = --v->cursor.col;

        if(col < v->len)
        {
            memmove(v->text + col, v->text + col + 1, v->len - col);
            v->len--;
            v->changed = true;
        }

        v->want = v->cursor.col;
        return;
    }

    if(v->cursor.line == 0) return;

    // The line goes to the end of the one before, unchecked, as the line being typed.
    char     here[RBE_LINE_MAX + 1], before[RBE_LINE_MAX * 2 + 2];
    uint32_t here_len = v->len;
    uint32_t line     = v->cursor.line - 1;

    memcpy(here, v->text, here_len + 1);

    size_t n = rbf_line_list(v->proc->lines[line], v->doc->prog->names, before, sizeof(before));

    if(n + here_len > RBE_LINE_MAX) return;

    if(v->cursor.line < v->proc->nlines)
    {
        del(v, v->proc, v->cursor.line);
        changed(v);
    }

    memcpy(before + n, here, here_len);
    v->cursor.line = line;
    v->cursor.col  = (uint32_t)n;
    v->want        = v->cursor.col;
    set_text(v, before, n + here_len);
}

void rbe_delete(rbe_view *v)
{
    load(v);

    uint32_t col = v->cursor.col;

    if(col < v->len)
    {
        memmove(v->text + col, v->text + col + 1, v->len - col);
        v->len--;
        v->changed = true;
        return;
    }

    if(v->cursor.line + 1 >= rbe_lines(v)) return;

    char text[RBE_LINE_MAX + 1];

    if(!pad(v)) return;

    memcpy(text, v->text, v->len + 1);
    join(v, v->cursor.line, col, text, v->len);
}

void rbe_tab(rbe_view *v, unsigned stops, bool overtype)
{
    if(!stops) stops = 8;

    uint32_t next = (v->cursor.col / stops + 1) * stops;

    if(next > RBE_LINE_MAX) return;

    if(overtype)
        v->cursor.col = next;
    else
        while(v->cursor.col < next && rbe_type(v, ' ', false)) {}

    v->want = v->cursor.col;
}

bool rbe_indent(rbe_view *v, unsigned cols, bool back)
{
    rbe_pos from, to;
    bool    lines;

    if(!rbe_selection(v, &from, &to, &lines) || !lines) return false;

    rbe_pos anchor = v->anchor, cursor = v->cursor;

    v->marking = false;

    for(uint32_t line = from.line; line <= to.line && line < v->proc->nlines; line++)
    {
        if(rbe_goto(v, line, 0).status != RBE_OK) break;

        if(back)
        {
            load(v);

            uint32_t n = 0;

            while(n < cols && n < v->len && v->text[n] == ' ') n++;

            for(uint32_t i = 0; i < n; i++) rbe_delete(v);
        }
        else
            for(unsigned i = 0; i < cols && rbe_type(v, ' ', false); i++) {}

        rbe_commit(v);
    }

    rbe_goto(v, cursor.line, cursor.col);
    v->anchor  = anchor;
    v->marking = true;
    return true;
}

static bool word_char(char c) { return isalnum((unsigned char)c) || c == '_' || c == '.' || c == '$' || c == '%'; }

void rbe_delete_word(rbe_view *v)
{
    load(v);

    uint32_t col = v->cursor.col, end = col;

    if(col >= v->len)
    {
        rbe_delete(v);
        return;
    }

    if(word_char(v->text[end]))
        while(end < v->len && word_char(v->text[end])) end++;
    else if(v->text[end] != ' ')
        end++;

    while(end < v->len && v->text[end] == ' ') end++;

    memmove(v->text + col, v->text + end, v->len - end + 1);
    v->len -= end - col;
    v->changed = true;
}

void rbe_delete_to_end(rbe_view *v)
{
    load(v);

    if(v->cursor.col >= v->len) return;

    v->len          = v->cursor.col;
    v->text[v->len] = '\0';
    v->changed      = true;
}

rbe_result rbe_enter(rbe_view *v)
{
    load(v);

    char     whole[RBE_LINE_MAX + 1], right[RBE_LINE_MAX + 1];
    uint32_t col = v->cursor.col < v->len ? v->cursor.col : v->len, indent = 0;

    memcpy(whole, v->text, v->len + 1);

    uint32_t whole_len = v->len;

    // The new line is indented as this one, or to the cursor when it stands in the blanks before the text.
    while(indent < whole_len && whole[indent] == ' ') indent++;

    if(indent == whole_len || indent > v->cursor.col) indent = v->cursor.col;

    // What goes to the new line, its blanks first taken away.
    uint32_t from = col;

    while(from < whole_len && whole[from] == ' ') from++;

    size_t right_len = whole_len - from;

    memcpy(right, whole + from, right_len);

    if(right_len)
    {
        v->text[col] = '\0';
        v->len       = col;
        v->changed   = true;
    }

    uint32_t   line = v->cursor.line;
    bool       past = line >= v->proc->nlines;
    rbe_result r    = rbe_commit(v);

    if(r.status == RBE_ERROR)
    {
        // The line is kept whole, as typed, and the cursor goes to its error.
        if(right_len && !rep(v, v->proc, line, whole, whole_len)) return result(RBE_NO_MEMORY);

        set_text(v, whole, whole_len);
        v->changed    = false;
        v->cursor.col = r.col;
        return r;
    }

    if(r.status != RBE_OK) return r;

    // An Enter on the empty last line makes a blank line of it.
    if(past && line >= v->proc->nlines)
    {
        if(!ins(v, v->proc, line, "", 0)) return result(RBE_NO_MEMORY);

        changed(v);
    }
    else if(right_len || line + 1 < v->proc->nlines)
    {
        char   text[RBE_LINE_MAX * 2 + 2];
        size_t n = 0;

        if(right_len)
        {
            memset(text, ' ', indent);
            n = indent + right_len > RBE_LINE_MAX ? RBE_LINE_MAX - indent : right_len;
            memcpy(text + indent, right, n);
            n += indent;
        }

        if(!ins(v, v->proc, line + 1, text, n)) return result(RBE_NO_MEMORY);

        changed(v);
    }

    v->cursor.line = line + 1;
    v->cursor.col  = indent;
    v->want        = indent;
    v->loaded      = false;
    return r;
}

rbe_result rbe_insert_line(rbe_view *v)
{
    rbe_result r = rbe_commit(v);

    if(r.status != RBE_OK) return r;

    if(v->cursor.line > v->proc->nlines) v->cursor.line = v->proc->nlines;

    if(!ins(v, v->proc, v->cursor.line, "", 0)) return result(RBE_NO_MEMORY);

    changed(v);
    v->loaded     = false;
    v->cursor.col = 0;
    return r;
}

/* ---- Words ------------------------------------------------------------------------------------------------------ */

rbe_result rbe_word_right(rbe_view *v)
{
    char     buf[RBE_LINE_MAX * 2 + 2];
    uint32_t line = v->cursor.line, col = v->cursor.col;
    size_t   n = rbe_line_text(v, line, buf, sizeof(buf));

    if(col < n && word_char(buf[col]))
        while(col < n && word_char(buf[col])) col++;

    while(col < n && !word_char(buf[col])) col++;

    // Past the line's last word: the next line's first.
    while(col >= n && line + 1 < rbe_lines(v))
    {
        n   = rbe_line_text(v, ++line, buf, sizeof(buf));
        col = 0;

        while(col < n && !word_char(buf[col])) col++;
    }

    if(col > n) col = (uint32_t)n;

    v->want = col;
    return rbe_goto(v, line, col);
}

rbe_result rbe_word_left(rbe_view *v)
{
    char     buf[RBE_LINE_MAX * 2 + 2];
    uint32_t line = v->cursor.line, col = v->cursor.col;
    size_t   n = rbe_line_text(v, line, buf, sizeof(buf));

    if(col > n) col = (uint32_t)n;

    for(;;)
    {
        while(col > 0 && !word_char(buf[col - 1])) col--;

        if(col > 0 || line == 0) break;

        n   = rbe_line_text(v, --line, buf, sizeof(buf));
        col = (uint32_t)n;
    }

    while(col > 0 && word_char(buf[col - 1])) col--;

    v->want = col;
    return rbe_goto(v, line, col);
}

/* ---- The selection ---------------------------------------------------------------------------------------------- */

void rbe_mark(rbe_view *v)
{
    if(v->marking) return;

    v->marking = true;
    v->anchor  = v->cursor;
}

void rbe_unmark(rbe_view *v) { v->marking = false; }

bool rbe_selection(const rbe_view *v, rbe_pos *from, rbe_pos *to, bool *lines)
{
    if(!v->marking) return false;

    rbe_pos a = v->anchor, c = v->cursor;

    if(a.line == c.line)
    {
        if(a.col == c.col) return false;

        *from  = (rbe_pos){a.line, a.col < c.col ? a.col : c.col};
        *to    = (rbe_pos){a.line, a.col < c.col ? c.col : a.col};
        *lines = false;
        return true;
    }

    rbe_pos first = a.line < c.line ? a : c, last = a.line < c.line ? c : a;

    if(last.col == 0) last.line--;

    *from  = (rbe_pos){first.line, 0};
    *to    = (rbe_pos){last.line, 0};
    *lines = true;
    return true;
}

char *rbe_copy(const rbe_view *v, size_t *len)
{
    rbe_pos from, to;
    bool    lines;
    char    buf[RBE_LINE_MAX * 2 + 2];

    if(!rbe_selection(v, &from, &to, &lines)) return NULL;

    if(!lines)
    {
        size_t n = rbe_line_text(v, from.line, buf, sizeof(buf));
        size_t a = from.col < n ? from.col : n, b = to.col < n ? to.col : n;
        char  *out = malloc(b - a + 1);

        if(!out) return NULL;

        memcpy(out, buf + a, b - a);
        out[b - a] = '\0';
        *len       = b - a;
        return out;
    }

    size_t size = 0, cap = 256;
    char  *out = malloc(cap);

    for(uint32_t l = from.line; out && l <= to.line; l++)
    {
        size_t n = rbe_line_text(v, l, buf, sizeof(buf));

        if(size + n + 2 > cap)
        {
            char *more = realloc(out, cap = (size + n + 2) * 2);

            if(!more)
            {
                free(out);
                return NULL;
            }

            out = more;
        }

        memcpy(out + size, buf, n);
        size += n;
        out[size++] = '\n';
    }

    if(!out) return NULL;

    out[size] = '\0';
    *len      = size;
    return out;
}

void rbe_clear(rbe_view *v)
{
    rbe_pos from, to;
    bool    lines;

    if(!rbe_selection(v, &from, &to, &lines)) return;

    v->marking = false;

    if(!lines)
    {
        load(v);

        uint32_t a = from.col < v->len ? from.col : v->len, b = to.col < v->len ? to.col : v->len;

        memmove(v->text + a, v->text + b, v->len - b + 1);
        v->len -= b - a;
        v->changed    = v->changed || b > a;
        v->cursor.col = from.col;
        v->want       = from.col;
        return;
    }

    // The cursor's line goes with the others, or is checked first when it stays.
    if(v->cursor.line < from.line || v->cursor.line > to.line)
        rbe_commit(v);
    else
    {
        v->loaded  = false;
        v->changed = false;
    }

    for(uint32_t l = to.line + 1; l-- > from.line;)
        if(l < v->proc->nlines) del(v, v->proc, l);

    changed(v);
    v->loaded      = false;
    v->cursor.line = from.line < rbe_lines(v) ? from.line : rbe_lines(v) - 1;
    v->cursor.col  = 0;
    v->want        = 0;
}

rbe_result rbe_paste(rbe_view *v, const char *text, size_t len)
{
    const char *nl = memchr(text, '\n', len);

    if(!nl)
    {
        rbe_type_text(v, text, len);
        return result(RBE_OK);
    }

    rbe_result r = rbe_commit(v);

    if(r.status != RBE_OK) return r;

    uint32_t   at    = v->cursor.line < v->proc->nlines ? v->cursor.line : v->proc->nlines;
    rbe_result first = result(RBE_OK);

    while(len)
    {
        nl = memchr(text, '\n', len);

        if(!nl) break;

        size_t n = (size_t)(nl - text);

        if(n && text[n - 1] == '\r') n--;

        if(n > RBE_LINE_MAX) n = RBE_LINE_MAX;

        rbf_line *line = ins(v, v->proc, at++, text, n);

        if(!line) return result(RBE_NO_MEMORY);

        if(line->error != RBF_MSG_NONE && first.status == RBE_OK)
        {
            first.status  = RBE_ERROR;
            first.message = rbf_msg_text(line->error);
            first.col     = line->error_col;
        }

        len -= (size_t)(nl - text) + 1;
        text = nl + 1;
    }

    changed(v);
    v->loaded      = false;
    v->cursor.line = at;
    v->cursor.col  = 0;

    // What follows the last line break goes into the line the cursor is on.
    if(len) rbe_type_text(v, text, len);

    return first;
}

char *rbe_delete_line(rbe_view *v, size_t *len)
{
    load(v);

    char *out = malloc(v->len + 2);

    if(!out) return NULL;

    memcpy(out, v->text, v->len);
    out[v->len]     = '\n';
    out[v->len + 1] = '\0';
    *len            = v->len + 1;

    if(v->cursor.line < v->proc->nlines)
    {
        del(v, v->proc, v->cursor.line);
        changed(v);
    }

    v->loaded  = false;
    v->changed = false;
    v->marking = false;
    return out;
}

/* ---- Finding ---------------------------------------------------------------------------------------------------- */

bool rbe_match(const char *text, size_t len, size_t col, const char *what, unsigned flags)
{
    size_t n = strlen(what);

    if(!n || col + n > len) return false;

    for(size_t i = 0; i < n; i++)
    {
        char a = text[col + i], b = what[i];

        if(!(flags & RBE_FIND_CASE))
        {
            a = (char)toupper((unsigned char)a);
            b = (char)toupper((unsigned char)b);
        }

        if(a != b) return false;
    }

    if(flags & RBE_FIND_WHOLE)
    {
        if(col > 0 && word_char(text[col - 1])) return false;
        if(col + n < len && word_char(text[col + n])) return false;
    }

    return true;
}

bool rbe_find(const rbe_view *v, const char *what, unsigned flags, rbe_pos from, rbe_pos *at)
{
    char buf[RBE_LINE_MAX * 2 + 2];

    for(uint32_t line = from.line; line < rbe_lines(v); line++)
    {
        size_t n = rbe_line_text(v, line, buf, sizeof(buf));

        for(size_t col = line == from.line ? from.col : 0; col < n; col++)
            if(rbe_match(buf, n, col, what, flags))
            {
                *at = (rbe_pos){line, (uint32_t)col};
                return true;
            }
    }

    return false;
}