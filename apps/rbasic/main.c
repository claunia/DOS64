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
 * @file main.c
 * @brief RBASIC.EXE's entry: QBasic's command line, and a program loaded, checked and run (D318, D328).
 *
 * Until the IDE comes, RBASIC runs the program it is given, as QBASIC /RUN does: the program's screen starts with
 * what DOS showed, a check's error or a run-time error is shown with QBasic's message and where it is, and a program
 * that ends with END, STOP or its last line says "Press any key to continue" on the screen's last row, as QBasic's
 * output screen does, while SYSTEM returns at once. The screen is left as the program left it.
 *
 * The interpreter prints through an rbi_console made over the console (screen/text.h): a small adapter, until the
 * interpreter takes the console, the files and the sound itself.
 */

#include <ctype.h>
#include <dos64.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check/check.h"
#include "dos64/host.h"
#include "front/program.h"
#include "interp/interp.h"

/** What the command line asked for. */
typedef struct
{
    const char *file;
    bool        run;     ///< /RUN
    bool        editor;  ///< /EDITOR, /ED
    bool        mbf;     ///< /MBF: MKS$, CVS and their kin in Microsoft's binary format, for the runtime.
    bool        mono;    ///< /B
    bool        most;    ///< /H
    bool        nohi;    ///< /NOHI
} options;

static void usage(void)
{
    printf("Starts Claunia's Rapid BASIC, which runs and compiles QBasic programs.\n\n"
           "RBASIC [/B] [/EDITOR] [/G] [/H] [/MBF] [/NOHI] [[/RUN] [drive:][path]filename]\n\n"
           "  /B        Uses a monochrome screen.\n"
           "  /EDITOR   Starts EDIT, the DOS64 Editor, instead. /ED is the same.\n"
           "  /G        Accepted, for CGA screens; it changes nothing.\n"
           "  /H        Shows the most lines the screen can.\n"
           "  /MBF      Makes MKS$, MKD$, CVS and CVD use Microsoft's binary format.\n"
           "  /NOHI     For screens without high intensity.\n"
           "  /RUN      Runs the program at once.\n"
           "  filename  The program, .BAS when it has no extension.\n");
}

/* ---- The interpreter's console, over RBASIC's ------------------------------------------------------------------- */

static void con_write(void *ctx, const uint8_t *text, size_t len) { rbs_write(ctx, text, len); }

static void con_newline(void *ctx) { rbs_print_end(ctx); }

static int con_column(void *ctx) { return rbs_pos(ctx); }

static int con_width(void *ctx) { return ((rbs_console *)ctx)->cols; }

static bool con_read_line(void *ctx, uint8_t *buf, size_t cap, size_t *len, bool stay)
{
    const uint8_t *text;
    size_t         length;

    if(rbs_line_input(ctx, NULL, 0, stay, &text, &length)) return false;

    *len = length < cap ? length : cap;
    memcpy(buf, text, *len);
    return true;
}

static int con_read_key(void *ctx, uint8_t key[2])
{
    size_t length = 0;

    rbs_inkey(ctx, key, &length);
    return (int)length;
}

static double con_timer(void *ctx) { return rbs_timer(ctx); }

/** Shows the screen now and then, and stops at Ctrl+Break. */
static bool hook(void *ctx, uint32_t stmt)
{
    (void)stmt;
    rbd_poll(ctx);
    return rbd_break(ctx);
}

/* ---- Loading and errors ----------------------------------------------------------------------------------------- */

/** The file's text, from malloc(); NULL with QBasic's error number in @p err. */
static char *load(const char *path, size_t *len, int *err)
{
    FILE *f = fopen(path, "rb");

    if(!f)
    {
        *err = RB_ERR_FILE_NOT_FOUND;
        return NULL;
    }

    char  *text = NULL;
    size_t size = 0, cap = 0;

    for(;;)
    {
        if(size == cap)
        {
            char *more = realloc(text, cap = cap ? cap * 2 : 16384);

            if(!more)
            {
                free(text);
                fclose(f);
                *err = RB_ERR_OUT_OF_MEMORY;
                return NULL;
            }

            text = more;
        }

        size_t got = fread(text + size, 1, cap - size, f);

        if(!got) break;

        size += got;
    }

    fclose(f);
    *len = size;
    return text;
}

/** The name as QBasic takes it: .BAS added when it has no extension. */
static void file_name(const char *given, char *out, size_t size)
{
    const char *base = given;

    for(const char *p = given; *p; p++)
        if(*p == '\\' || *p == '/' || *p == ':') base = p + 1;

    snprintf(out, size, strchr(base, '.') ? "%s" : "%s.BAS", given);
}

/**
 * Says what is wrong and where: the message, the line in its procedure (counted from 1, as QBasic's editor shows
 * them), the procedure's name when it is not the main module, and the line as listed.
 */
static void report(const rbf_program *prog, const char *file, const char *message, uint32_t proc, uint32_t line)
{
    const char *base = file;

    for(const char *p = file; *p; p++)
        if(*p == '\\' || *p == '/' || *p == ':') base = p + 1;

    if(proc < prog->nprocs && prog->procs[proc]->name != RBF_NO_NAME)
        printf("%s in line %u of %s in %s\n", message, line + 1, rbf_names_text(prog->names, prog->procs[proc]->name),
               base);
    else
        printf("%s in line %u of %s\n", message, line + 1, base);

    if(proc < prog->nprocs && line < prog->procs[proc]->nlines)
    {
        char *text = rbf_line_list_alloc(prog->procs[proc]->lines[line], prog->names);

        if(text) printf("  %s\n", text);

        free(text);
    }
}

/** Whether the statement the program ended at ended it with SYSTEM. */
static bool ended_by_system(const rbir_program *ir, uint32_t stmt)
{
    if(stmt >= ir->nstmts) return false;

    const rbir_proc *proc = ir->procs[ir->stmts[stmt].irproc];

    for(uint32_t pc = ir->stmts[stmt].insn + 1; pc < proc->ncode && proc->code[pc].op != RBIR_STMT; pc++)
        if(proc->code[pc].op == RBIR_END) return proc->code[pc].x == RBIR_END_SYSTEM;

    return false;
}

/** "Press any key to continue" on the last row, as QBasic's output screen says when a program ends. */
static void press_any_key(rbd_host *h, rbs_console *c)
{
    static const char prompt[] = "Press any key to continue";
    int               page     = c->active_page;
    uint8_t           row[2 * 80];
    uint8_t          *cells     = c->vram + (size_t)page * c->page_size + (size_t)(c->rows - 1) * c->cols * 2;
    int               saved_row = c->cursor_row[page], saved_col = c->cursor_col[page];

    if(c->mode == 0) memcpy(row, cells, (size_t)c->cols * 2);

    c->cursor_row[page] = c->rows;
    c->cursor_col[page] = 1;
    rbs_write(c, (const uint8_t *)prompt, sizeof(prompt) - 1);
    rbd_wait_key(h);

    // In SCREEN 0 the screen is DOS's again: the row is as it was, the cursor where the program left it.
    if(c->mode == 0) memcpy(cells, row, (size_t)c->cols * 2);

    c->cursor_row[page] = saved_row;
    c->cursor_col[page] = saved_col;
}

/** /EDITOR: DOS64's EDIT, which is its own program (D017), beside RBASIC. */
static int run_editor(const char *self, const char *file)
{
    char path[512];

    snprintf(path, sizeof(path), "%s", self);

    char *slash = strrchr(path, '\\');

    snprintf(slash ? slash + 1 : path, sizeof(path) - (size_t)(slash ? slash + 1 - path : 0), "EDIT.EXE");

    int64_t r = dos64_exec(path, file ? file : "", NULL, 0);

    if(r < 0)
    {
        printf("EDIT cannot be run.\n");
        return 1;
    }

    return (int)(r & 0xFF);
}

/* ---- Running ---------------------------------------------------------------------------------------------------- */

static int run(const options *o)
{
    char   path[512];
    size_t len = 0;
    int    err = 0;

    file_name(o->file, path, sizeof(path));

    char *text = load(path, &len, &err);

    if(!text)
    {
        printf("%s\n", rb_error_message(err));
        return 1;
    }

    rbf_program *prog = rbf_program_new();

    if(!prog || !rbf_program_load(prog, text, len))
    {
        free(text);
        rbf_program_free(prog);
        printf("%s\n", rb_error_message(RB_ERR_OUT_OF_MEMORY));
        return 1;
    }

    free(text);

    rbir_program *ir = NULL;
    rbc_error     check;

    if(!rbc_check(prog, &ir, &check))
    {
        report(prog, path, check.text, check.proc, check.line);
        rbf_program_free(prog);
        return 1;
    }

    static rbd_host    host;
    static rbs_console console;
    static rbg_screen  gfx;
    rbs_env            env;

    if(!rbd_init(&host))
    {
        printf("%s\n", rb_error_message(RB_ERR_OUT_OF_MEMORY));
        return 1;
    }

    rbd_env(&host, &env);
    rbg_init(&gfx);
    rbs_init(&console, &gfx, &env);
    rbd_attach(&host, &console);

    rbi_console con = {&console, con_write, con_newline, con_column, con_width, con_read_line, con_read_key, con_timer};
    rbi_machine *m  = rbi_new(ir, &con, 0);
    int          code = 0;

    if(!m)
    {
        rbd_end(&host);
        printf("%s\n", rb_error_message(RB_ERR_OUT_OF_MEMORY));
        code = 1;
    }
    else
    {
        rbi_set_hook(m, hook, &host);

        rbi_status status = rbi_run(m, 0);

        if(status == RBI_ERROR)
        {
            const rbir_stmt *s = &ir->stmts[rbi_stmt(m)];

            bool mid_line = rbs_pos(&console) > 1;

            rbd_end(&host);

            if(mid_line) printf("\n");

            report(prog, path, rbi_error_text(rbi_error(m)), s->proc, s->line);
            code = 1;
        }
        else
        {
            if(status != RBI_BREAK && !(status == RBI_END && ended_by_system(ir, rbi_stmt(m))))
                press_any_key(&host, &console);

            rbd_end(&host);
        }

        rbi_free(m);
    }

    rbs_free(&console);
    rbir_program_free(ir);
    rbf_program_free(prog);
    return code;
}

int main(int argc, char *argv[])
{
    options o = {0};

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] != '/')
        {
            if(o.file)
            {
                printf("Too many parameters - %s\n", a);
                return 1;
            }

            o.file = a;
            continue;
        }

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }

        if(!dos64_stricmp(a, "/RUN"))
            o.run = true;
        else if(!dos64_stricmp(a, "/EDITOR") || !dos64_stricmp(a, "/ED"))
            o.editor = true;
        else if(!dos64_stricmp(a, "/MBF"))
            o.mbf = true;
        else if(!dos64_stricmp(a, "/B"))
            o.mono = true;
        else if(!dos64_stricmp(a, "/H"))
            o.most = true;
        else if(!dos64_stricmp(a, "/NOHI"))
            o.nohi = true;
        else if(dos64_stricmp(a, "/G"))
        {
            printf("Invalid switch - %s\n", a);
            return 1;
        }
    }

    if(o.editor) return run_editor(argc ? argv[0] : "", o.file);

    if(!o.file)
    {
        printf("RBASIC's editor is not there yet: RBASIC /RUN filename runs a program.\n");
        return 1;
    }

    return run(&o);
}