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
 * @brief RBASIC.EXE's entry: QBasic's command line, the IDE, and /EXE (D318, D328, D330, D331).
 *
 * RBASIC starts its IDE, with the program it is given; with /RUN it runs it at once and comes back to the IDE when it
 * ends, as QBasic does, unless it ends with SYSTEM. /EDITOR runs DOS64's EDIT, which is its own program (D017). /EXE
 * compiles the program to an executable beside it, without the IDE: a check's error is shown with QBasic's message,
 * where it is and the line as RBASIC lists it.
 */

#include <ctype.h>
#include <dos64.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <shell/listing.h>

#include "check/check.h"
#include "comp/comp.h"
#include "front/program.h"
#include "ide/ide.h"
#include "interp/interp.h"
#include "runtime/string.h"

/** Room for a path in UTF-8, each of 260 characters taking up to four bytes. */
#define LISTED_BYTES 1040

/** What the command line asked for. */
typedef struct
{
    const char *file;
    bool        run;           ///< /RUN
    bool        exe;           ///< /EXE: compiles the program to an executable
    bool        checks;        ///< /D: the executable checks overflow and subscripts, and stops at Ctrl+Break
    bool        editor;        ///< /EDITOR, /ED
    bool        mbf;           ///< /MBF: MKS$, CVS and their kin in Microsoft's binary format, for the runtime.
    bool        mono;          ///< /B
    bool        most;          ///< /H
    bool        nohi;          ///< /NOHI
    char        command[128];  ///< What follows the file's name: the program's COMMAND$, in capitals (D336).
} options;

static void usage(void)
{
    printf("Starts Claunia's Rapid BASIC, which runs and compiles QBasic programs.\n\n"
           "RBASIC [/B] [/EDITOR] [/G] [/H] [/MBF] [/NOHI] [[/RUN] [drive:][path]filename\n"
           "       [arguments]]\n"
           "RBASIC /EXE [/D] [/MBF] [drive:][path]filename\n\n"
           "  /B        Uses a monochrome screen.\n"
           "  /EDITOR   Starts EDIT, the DOS64 Editor, instead. /ED is the same.\n"
           "  /G        Accepted, for CGA screens; it changes nothing.\n"
           "  /H        Shows the most lines the screen can.\n"
           "  /MBF      Makes MKS$, MKD$, CVS and CVD use Microsoft's binary format.\n"
           "  /NOHI     For screens without high intensity.\n"
           "  /RUN      Runs the program at once.\n"
           "  /EXE      Compiles the program to an executable of the same name, .EXE.\n"
           "  /D        With /EXE: checks overflow and subscripts, and lets Ctrl+Break\n"
           "            stop the program anywhere.\n"
           "            /MBF with /EXE makes the program use Microsoft's binary format.\n"
           "  filename  The program, .BAS when it has no extension.\n"
           "  arguments What COMMAND$ gives the program, in capitals.\n");
}

/* ---- The interpreter's console, over RBASIC's ------------------------------------------------------------------- */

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
    // The file's name as DIR lists it: by its alias where the code page does not spell it.
    char        listed[LISTED_BYTES];
    const char *base = shell_list_path(file, listed, sizeof(listed));

    for(const char *p = listed; *p; p++)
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

/* ---- Compiling -------------------------------------------------------------------------------------------------- */

/** /EXE: the program compiled into NAME.EXE beside it, from RBRT.OVL in RBASIC\ beside RBASIC.EXE. */
static int make_exe(const char *self, const char *path, const rbf_program *prog, const rbir_program *ir, bool checks,
                    bool mbf)
{
    char runtime[512], exe[512];

    snprintf(runtime, sizeof(runtime), "%s", self);

    char *slash = strrchr(runtime, '\\');

    snprintf(slash ? slash + 1 : runtime, sizeof(runtime) - (size_t)(slash ? slash + 1 - runtime : 0),
             "RBASIC\\RBRT.OVL");
    snprintf(exe, sizeof(exe), "%s", path);

    char *base = exe, *dot;

    for(char *p = exe; *p; p++)
        if(*p == '\\' || *p == '/' || *p == ':') base = p + 1;

    if((dot = strrchr(base, '.')) != NULL) *dot = 0;

    strncat(exe, ".EXE", sizeof(exe) - strlen(exe) - 1);

    // The source's name its run-time errors give, and the executable's, as DIR lists them: by their aliases where the
    // code page does not spell them.
    char        listed[LISTED_BYTES];
    const char *name = shell_list_path(path, listed, sizeof(listed));

    for(const char *p = listed; *p; p++)
        if(*p == '\\' || *p == '/' || *p == ':') name = p + 1;

    rbx_options o = {.checks = checks, .mbf = mbf};
    rbx_result  r = rbx_make_exe_file(ir, prog, name, &o, runtime, exe);

    if(r != RBX_MADE)
    {
        printf("%s\n", rbx_result_text(r));
        return 1;
    }

    printf("%s made.\n", shell_list_path(exe, listed, sizeof(listed)));
    return 0;
}

/* ---- Running ---------------------------------------------------------------------------------------------------- */

static int compile(const options *o, const char *self)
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

    int code = make_exe(self, path, prog, ir, o->checks, o->mbf);

    rbir_program_free(ir);
    rbf_program_free(prog);
    return code;
}

int main(int argc, char *argv[], char *envp[])
{
    options o = {0};

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        // What follows the program's name is its COMMAND$, in capitals, as QuickBASIC's programs had it.
        if(o.file)
        {
            size_t at = strlen(o.command);

            snprintf(o.command + at, sizeof(o.command) - at, "%s%s", at ? " " : "", a);

            for(char *p = o.command + at; *p; p++) *p = (char)toupper((unsigned char)*p);

            continue;
        }

        if(a[0] != '/')
        {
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
        else if(!dos64_stricmp(a, "/EXE"))
            o.exe = true;
        else if(!dos64_stricmp(a, "/D"))
            o.checks = true;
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

    if(o.exe)
    {
        if(!o.file)
        {
            printf("Required parameter missing\n");
            return 1;
        }

        return compile(&o, argc ? argv[0] : "");
    }

    // /MBF is the runtime's, for every program the IDE runs
    rbrt_set_mbf(o.mbf);

    ide_args args = {
        .file    = o.file,
        .run     = o.run && o.file,
        .mono    = o.mono,
        .most    = o.most,
        .nohi    = o.nohi,
        .mbf     = o.mbf,
        .program = argc ? argv[0] : NULL,
        .envp    = envp,
        .command = o.command,
    };

    return ide_main(&args);
}