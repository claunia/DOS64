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
 * @file run.c
 * @brief Programs run from the IDE: checked, run on the interpreter, their screen shown and kept for F4 (D330).
 *
 * Start checks the program (check/check.h) and shows its error in the editor, at its line, as QBasic does; then a
 * machine is made (interp/interp.h) on DOS64's host and run. Its screen is the output screen: it starts with what the
 * last program, or DOS, left on it, as QBasic's does, shows while the program runs, says "Press any key to continue"
 * on its last row when the program ends, and comes back with F4. A run-time error goes back to the editor at its
 * statement, with QBasic's message.
 *
 * The machine is kept after it stops, which is how the debugger will go on: rbi_run() returns at STOP, at Ctrl+Break
 * and when the hook asks it to break (Step, breakpoints), and Continue runs it again from its statement. A change to
 * the program after that makes the next Continue start the program again.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include "check/check.h"
#include "ide/ide.h"

static void show_statement(ide *e, uint32_t stmt, bool error, int err);
static void show_ide(ide *e);

/**
 * Called at each statement: the screen is shown now and then, Ctrl+Break stops the program, and the debugger stops it
 * where Step, Procedure Step or a breakpoint asks (edit/debug.h). With Trace On, each statement is shown highlighted
 * in the editor before it runs, as QBasic shows it, and the program's screen comes back for it.
 */
static bool hook(void *ctx, uint32_t stmt)
{
    ide *e = ctx;

    rbd_poll(&e->host);

    if(rbd_break(&e->host)) return true;

    if(e->in_immediate || !e->machine) return false;

    if(rbe_debug_stop(&e->debug, rbe_debug_line(e->doc.prog, e->ir, stmt), rbi_depth(e->machine))) return true;

    // Trace On shows each statement, where the program's screen is text that the editor can give back.
    if(e->debug.trace && rbi_console(e->machine)->mode == 0)
    {
        show_ide(e);
        show_statement(e, stmt, false, 0);
        ide_redraw(e);
        tui_flush(&e->screen);
        ide_put_output(e);
        rbd_show(&e->host);
    }

    return false;
}

/** Puts the output screen back on DOS64's screen, in the text mode it was in. */
void ide_put_output(ide *e)
{
    dos64_video_mode mode;

    // The output screen is the program's: no mouse pointer of the IDE's on it.
    if(!e->mouse_hidden)
    {
        dos64_mouse_hide();
        e->mouse_hidden = true;
    }

    if(dos64_video_get_mode(&mode) >= 0 && (int)mode.rows != e->output_rows)
        dos64_video_text_rows((unsigned)e->output_rows);

    dos64_video_blink(1);

    for(int r = 0; r < e->output_rows && e->output; r++)
        dos64_video_write_cells((unsigned)r, 0, e->output + (size_t)r * e->output_cols, (size_t)e->output_cols);

    dos64_video_set_cursor(e->output_row, e->output_col, 0);
    dos64_video_cursor_shape(14, 15, 0);
}

/** Back to the IDE's screen: its text mode, bright backgrounds, everything drawn again. */
static void show_ide(ide *e)
{
    dos64_video_mode mode;

    if(dos64_video_get_mode(&mode) < 0 || mode.graphics || (int)mode.columns != (int)e->screen.columns)
        dos64_video_set_mode(DOS64_VIDEO_TEXT_80X25, 0);

    if(dos64_video_get_mode(&mode) >= 0 && (int)mode.rows != (int)e->screen.rows) dos64_video_text_rows(e->screen.rows);

    dos64_video_blink(0);

    if(e->mouse_hidden)
    {
        dos64_mouse_show();
        e->mouse_hidden = false;
    }

    ide_redraw(e);
    e->screen.dirty_top    = 0;
    e->screen.dirty_bottom = (int)e->screen.rows - 1;
}

/** "Press any key to continue" on the last row, as QBasic's output screen says when a program ends. */
static void press_any_key(ide *e, rbs_console *c)
{
    static const char prompt[]  = "Press any key to continue";
    int               page      = c->active_page;
    int               saved_row = c->cursor_row[page], saved_col = c->cursor_col[page];
    uint8_t           row[2 * 80];
    uint8_t          *cells = c->vram + (size_t)page * c->page_size + (size_t)(c->rows - 1) * c->cols * 2;

    if(c->mode == 0) memcpy(row, cells, (size_t)c->cols * 2);

    c->cursor_row[page] = c->rows;
    c->cursor_col[page] = 1;
    rbs_write(c, (const uint8_t *)prompt, sizeof(prompt) - 1);
    rbd_wait_key(&e->host);

    // The prompt is not part of the output screen F4 shows.
    if(c->mode == 0) memcpy(cells, row, (size_t)c->cols * 2);

    c->cursor_row[page] = saved_row;
    c->cursor_col[page] = saved_col;
}

/** Keeps the console's text page as the output screen F4 shows and the next program starts with. */
static void keep_output(ide *e, rbs_console *c)
{
    if(c->mode != 0)
    {
        ide_capture_output(e);
        return;
    }

    int       rows = c->rows, cols = c->cols;
    uint16_t *cells = realloc(e->output, (size_t)rows * cols * sizeof(uint16_t));

    if(!cells) return;

    const uint8_t *page = rbs_visible_cells(c);

    for(int i = 0; i < rows * cols; i++) cells[i] = (uint16_t)(page[i * 2] | page[i * 2 + 1] << 8);

    e->output      = cells;
    e->output_rows = rows;
    e->output_cols = cols;

    int  row, col;
    bool visible;

    rbs_cursor(c, &row, &col, &visible);
    e->output_row = (unsigned)(row > 0 ? row - 1 : 0);
    e->output_col = (unsigned)(col > 0 ? (col > cols ? cols - 1 : col - 1) : 0);
}

void ide_run_end(ide *e)
{
    if(e->machine) rbi_free(e->machine);

    if(e->ir) rbir_program_free(e->ir);

    e->machine       = NULL;
    e->ir            = NULL;
    e->resumable     = false;
    e->current.shown = false;
}

/** Shows statement @p stmt of the machine's program in the editor as the current statement. */
static void show_statement(ide *e, uint32_t stmt, bool error, int err)
{
    const rbir_stmt *s    = &e->ir->stmts[stmt];
    rbf_proc        *proc = s->proc < e->doc.prog->nprocs ? e->doc.prog->procs[s->proc] : e->doc.prog->procs[0];

    e->current.shown = true;
    e->current.proc  = proc;
    e->current.line  = s->line;
    e->current.from  = s->col;

    // To the end of the statement and a column after it, its colon or a blank, as QBasic 1.1 highlights it.
    char   text[RBE_LINE_MAX * 2 + 2];
    size_t n = s->line < proc->nlines ? rbf_line_list(proc->lines[s->line], e->doc.prog->names, text, sizeof(text)) : 0;
    size_t end    = s->col;
    bool   quoted = false;

    while(end < n && (quoted || text[end] != ':'))
    {
        if(text[end] == '"') quoted = !quoted;

        end++;
    }

    e->current.to = (uint16_t)(end + 1);

    if(error)
        ide_show_error(e, proc, s->line, s->col, rbi_error_text(err), true);
    else
    {
        ide_show_proc(e, proc);
        ide_window_active(e)->view.cursor = (rbe_pos){s->line, s->col};
    }
}

/** Runs the machine from where it is, as @p mode asks, with its screen, until it stops; then the IDE again. */
static void run_machine(ide *e, rbe_run_mode mode)
{
    rbs_console *console = rbi_console(e->machine);

    // From the statement it stopped at, which a breakpoint does not stop again.
    rbe_debug_go(&e->debug, mode, e->resumable ? rbe_debug_line(e->doc.prog, e->ir, rbi_stmt(e->machine)) : NULL,
                 rbi_depth(e->machine));

    e->current.shown = false;
    ide_put_output(e);
    rbd_attach(&e->host, console);
    rbd_attach_hw(&e->host, rbi_hw(e->machine));

    // A Ctrl+Break typed in the editor is not the program's.
    rbd_break(&e->host);
    rbi_set_hook(e->machine, hook, e);

    rbi_status status      = rbi_run(e->machine, 0);
    bool       from_switch = e->run_switch;

    e->run_switch = false;

    switch(status)
    {
        case RBI_END:
            if(rbi_system(e->machine) && from_switch)
            {
                rbd_end(&e->host);
                keep_output(e, console);
                e->system = true;
                e->quit   = true;
                ide_run_end(e);
                return;
            }

            press_any_key(e, console);
            rbd_end(&e->host);
            keep_output(e, console);
            e->resumable = false;
            show_ide(e);
            break;
        case RBI_ERROR:
        {
            int      err  = rbi_error(e->machine);
            uint32_t stmt = rbi_stmt(e->machine);

            rbd_end(&e->host);
            keep_output(e, console);
            e->resumable = false;
            show_ide(e);
            show_statement(e, stmt, true, err);
            break;
        }
        default:
            // STOP, Ctrl+Break, or the hook's break: the editor at the statement, which Continue runs.
            rbd_end(&e->host);
            keep_output(e, console);
            e->resumable = true;
            show_ide(e);
            show_statement(e, rbi_stmt(e->machine), false, 0);
            break;
    }
}

/** Checks the program and makes a machine for it, or shows the checker's error. */
static bool prepare(ide *e)
{
    if(!ide_commit_all(e)) return false;

    ide_run_end(e);
    rbe_debug_prune(&e->debug, e->doc.prog);

    rbc_error err;

    if(!rbc_check(e->doc.prog, &e->ir, &err))
    {
        rbf_proc *proc = err.proc < e->doc.prog->nprocs ? e->doc.prog->procs[err.proc] : e->doc.prog->procs[0];

        e->ir = NULL;
        ide_show_proc(e, proc);
        ide_show_error(e, proc, err.line, err.col, err.text, err.token != UINT32_MAX);
        return false;
    }

    rbs_env             env;
    static rbsnd_output sound;

    rbd_env(&e->host, &env);
    rbd_sound(&e->host, &sound);

    rbi_host h = {
        .screen      = env,
        .files       = &rbd_io,
        .files_ctx   = &e->host,
        .sound       = &sound,
        .environment = (const char *const *)e->envp,
        .command     = e->command,
    };

    rbd_hw(&e->host, &h.hw);
    e->machine = rbi_new(e->ir, &h, 0);

    if(!e->machine)
    {
        ide_run_end(e);
        ide_message(e, "Out of memory", "OK|Help");
        return false;
    }

    e->ir_generation = e->doc.generation;
    return true;
}

void ide_start(ide *e)
{
    if(prepare(e)) run_machine(e, RBE_GO);
}

/** Whether a stopped program can go on: stopped, and not changed since it was made. */
static bool can_go_on(ide *e)
{
    if(!e->machine || !e->resumable || e->ir_generation != e->doc.generation) return false;

    return ide_commit_all(e) && e->ir_generation == e->doc.generation;
}

void ide_continue(ide *e)
{
    // A program stopped and not changed since goes on; otherwise it starts.
    if(can_go_on(e))
        run_machine(e, RBE_GO);
    else
        ide_start(e);
}

void ide_restart(ide *e)
{
    // A new machine at the program's first statement, which Continue or Step will run.
    if(prepare(e))
    {
        e->resumable = true;

        if(e->ir->nstmts) show_statement(e, 0, false, 0);
    }
}

void ide_step(ide *e, bool over)
{
    // Without a stopped program, the first statement shown, not run, as QBasic 1.1's first F8 does.
    if(!can_go_on(e))
    {
        ide_restart(e);
        return;
    }

    run_machine(e, over ? RBE_PROCEDURE_STEP : RBE_STEP);
}

void ide_toggle_breakpoint(ide *e)
{
    ide_window *w = ide_view_window(e);

    ide_handle_result(e, rbe_commit(&w->view));

    const rbf_line *line = rbe_line(&w->view, w->view.cursor.line);

    if(line) rbe_debug_toggle(&e->debug, line);
}

void ide_set_next_statement(ide *e)
{
    if(!can_go_on(e))
    {
        ide_restart(e);

        if(!e->resumable) return;
    }

    ide_window *w    = ide_view_window(e);
    uint32_t    proc = 0, stmt = UINT32_MAX;

    for(uint32_t i = 0; i < e->doc.prog->nprocs; i++)
        if(e->doc.prog->procs[i] == w->view.proc) proc = i;

    // The line's statement where the cursor is, or its first.
    for(uint32_t i = 0; i < e->ir->nstmts; i++)
    {
        const rbir_stmt *s = &e->ir->stmts[i];

        if(s->proc != proc || s->line != w->view.cursor.line) continue;

        if(stmt == UINT32_MAX || s->col <= w->view.cursor.col) stmt = i;
    }

    if(stmt == UINT32_MAX)
    {
        ide_message(e, "There is no statement on this line.", "OK");
        return;
    }

    if(!rbi_set_stmt(e->machine, stmt))
    {
        ide_message(e, "The next statement must be in the procedure that is running.", "OK");
        return;
    }

    show_statement(e, stmt, false, 0);
}

void ide_output_screen(ide *e)
{
    ide_put_output(e);

    if(e->machine)
    {
        rbs_console *console = rbi_console(e->machine);

        rbd_attach(&e->host, console);
        rbd_attach_hw(&e->host, rbi_hw(e->machine));
        rbd_show(&e->host);
        rbd_wait_key(&e->host);
        rbd_end(&e->host);
    }
    else
        rbd_wait_key(&e->host);

    // A key typed to come back is not the editor's.
    show_ide(e);
}

/** The console's text as a program left it, to tell whether a line of the Immediate window wrote to it. */
static uint8_t *snapshot(rbs_console *c, size_t *size)
{
    *size = c->mode == 0 ? (size_t)c->rows * (size_t)c->cols * 2 : 0;

    uint8_t *copy = *size ? malloc(*size) : NULL;

    if(copy) memcpy(copy, rbs_visible_cells(c), *size);

    return copy;
}

/**
 * After a line of the Immediate window: "Press any key to continue" when it wrote to the screen, as QBasic 1.1 says
 * after PRINT there and not after an assignment (measured).
 */
static void after_immediate(ide *e, rbs_console *c, const uint8_t *before, size_t size, int mode)
{
    if(c->mode != mode || (size && before && memcmp(before, rbs_visible_cells(c), size))) press_any_key(e, c);
}

/** The line in the stopped program, among its variables (D336); false when it must run as a program of its own. */
static bool immediate_in_program(ide *e, const char *text, size_t len)
{
    if(!can_go_on(e)) return false;

    const rbir_stmt *s     = &e->ir->stmts[rbi_stmt(e->machine)];
    rbir_program    *ir    = NULL;
    uint32_t         first = 0, last = 0;
    rbc_error        err;
    rbe_imm_status   status =
        rbe_debug_immediate(e->doc.prog, e->ir, s->proc, s->irproc, text, len, &ir, &first, &last, &err);

    switch(status)
    {
        case RBE_IMM_ERROR:
            ide_message(e, err.text, "OK|Help");
            return true;
        case RBE_IMM_NEW_SLOTS:
            ide_message(e,
                        "This line makes a variable the stopped program does not have.\nRestart the program to use it.",
                        "OK");
            return true;
        case RBE_IMM_NO_MEMORY:
            ide_message(e, "Out of memory", "OK|Help");
            return true;
        case RBE_IMM_EMPTY:
            return true;
        default:
            break;
    }

    rbs_console *console = rbi_console(e->machine);
    size_t       size;

    ide_put_output(e);
    rbd_attach(&e->host, console);
    rbd_attach_hw(&e->host, rbi_hw(e->machine));
    rbd_show(&e->host);

    int      mode   = console->mode;
    uint8_t *before = snapshot(console, &size);

    rbd_break(&e->host);
    rbi_set_hook(e->machine, hook, e);
    e->in_immediate = true;

    rbi_status result = rbi_immediate(e->machine, ir, first, last);

    e->in_immediate = false;
    rbir_program_free(ir);

    if(result == RBI_END)
    {
        // The line ended the program, as END does.
        press_any_key(e, console);
        rbd_end(&e->host);
        keep_output(e, console);
        free(before);
        ide_run_end(e);
        show_ide(e);
        return true;
    }

    after_immediate(e, console, before, size, mode);
    free(before);
    rbd_end(&e->host);
    keep_output(e, console);
    show_ide(e);

    if(result == RBI_ERROR) ide_message(e, rbi_error_text(rbi_error(e->machine)), "OK|Help");

    return true;
}

void ide_execute_immediate(ide *e, const char *text, size_t len)
{
    rbe_view  *v = &e->immediate.view;
    rbe_result r = rbe_commit(v);

    (void)text;
    (void)len;

    if(r.status != RBE_OK)
    {
        ide_handle_result(e, r);
        return;
    }

    uint32_t line = v->cursor.line;

    if(line >= v->proc->nlines || !v->proc->lines[line]->body)
    {
        rbe_goto(v, line + 1, 0);
        return;
    }

    char   buf[RBE_LINE_MAX * 2 + 2];
    size_t n = rbe_line_text(v, line, buf, sizeof(buf));

    // In a stopped program, among its variables; otherwise as a program of its own.
    if(immediate_in_program(e, buf, n))
    {
        rbe_goto(v, line + 1, 0);
        return;
    }

    rbf_program *prog = rbf_program_new();

    if(!prog || !rbf_program_insert_line(prog, prog->procs[0], 0, buf, n))
    {
        rbf_program_free(prog);
        return;
    }

    rbir_program *ir = NULL;
    rbc_error     err;

    if(!rbc_check(prog, &ir, &err))
    {
        ide_message(e, err.text, "OK|Help");
        rbf_program_free(prog);
        return;
    }

    rbs_env             env;
    static rbsnd_output sound;

    rbd_env(&e->host, &env);
    rbd_sound(&e->host, &sound);

    rbi_host h = {.screen      = env,
                  .files       = &rbd_io,
                  .files_ctx   = &e->host,
                  .sound       = &sound,
                  .environment = (const char *const *)e->envp,
                  .command     = e->command};
    rbd_hw(&e->host, &h.hw);

    rbi_machine *m = rbi_new(ir, &h, 0);

    if(m)
    {
        rbs_console *console = rbi_console(m);
        size_t       size;

        ide_put_output(e);
        rbd_attach(&e->host, console);
        rbd_attach_hw(&e->host, rbi_hw(m));

        int      mode   = console->mode;
        uint8_t *before = snapshot(console, &size);

        rbd_break(&e->host);
        e->in_immediate = true;
        rbi_set_hook(m, hook, e);

        rbi_status status = rbi_run(m, 0);
        int        error  = status == RBI_ERROR ? rbi_error(m) : 0;

        e->in_immediate = false;
        after_immediate(e, console, before, size, mode);
        free(before);
        rbd_end(&e->host);
        keep_output(e, console);
        rbi_free(m);
        show_ide(e);

        if(error) ide_message(e, rbi_error_text(error), "OK|Help");
    }

    rbir_program_free(ir);
    rbf_program_free(prog);
    rbe_goto(v, line + 1, 0);
}