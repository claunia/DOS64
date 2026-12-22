// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file rbrt.c
 * @brief RBRT.OVL's entry: RBASIC's runtime, which runs the compiled program Make EXE File added to a copy of it
 *        (D319, D331).
 *
 * The program is the section named .rbprog after the image's last, which RBRT.OVL itself does not have: the entry
 * finds it in its own image's headers, opens it, sets up the runtime on DOS64 (dos64/host.h) as RBASIC does to run a
 * program, and calls the program's code. A compiled program's screen starts with what DOS's screen showed and is left
 * as the program left it, without "Press any key to continue"; a run-time error ends it with QBasic's message and
 * where it is, and exit code 1.
 */

#include <ctype.h>
#include <dos64.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "comp/crt.h"
#include "dos64/host.h"
#include "runtime/string.h"

/** The program's section in the image in memory, or NULL when there is none. */
static const uint8_t *find_program(size_t *size)
{
    const uint8_t *image = dos64_get_pib()->image;
    uint32_t       pe    = *(const uint32_t *)(image + 0x3C);
    const uint8_t *coff  = image + pe + 4;
    uint16_t       n = *(const uint16_t *)(coff + 2), opt = *(const uint16_t *)(coff + 16);
    const uint8_t *s = coff + 20 + opt;
    for(uint16_t i = 0; i < n; i++, s += 40)
        if(!memcmp(s, RBX_SECTION, sizeof RBX_SECTION))
        {
            *size = *(const uint32_t *)(s + 8);
            return image + *(const uint32_t *)(s + 12);
        }
    return NULL;
}

static void poll(void *ctx) { rbd_poll(ctx); }

static bool brk(void *ctx) { return rbd_break(ctx); }

/** COMMAND$: the command line without its leading blanks, in capitals, as QuickBASIC's programs had it. */
static char *command_line(void)
{
    const char *line = dos64_get_pib()->command_line;
    if(!line) line = "";
    while(*line == ' ' || *line == '\t') line++;
    char *copy = malloc(strlen(line) + 1);
    if(!copy) return NULL;
    for(size_t i = 0;; i++)
    {
        copy[i] = (char)toupper((unsigned char)line[i]);
        if(!line[i]) break;
    }
    return copy;
}

int main(int argc, char *argv[], char *envp[])
{
    (void)argc;
    (void)argv;
    size_t         size    = 0;
    const uint8_t *section = find_program(&size);
    if(!section)
    {
        printf("RBRT.OVL is the runtime of the programs RBASIC compiles: RBASIC /EXE makes them.\n");
        return 1;
    }
    rbx_image img;
    if(!rbx_image_open(&img, section, size))
    {
        printf("This program was not made by this version of RBASIC, or is damaged.\n");
        return 1;
    }

    // Compiled by RBASIC /MBF: the runtime's MKS$, MKD$, CVS and CVD in Microsoft Binary Format
    rbrt_set_mbf(img.header->flags & RBX_HF_MBF);

    static rbd_host host;
    rbsnd_output    sound;
    char           *command = command_line();
    rbi_host        h       = {
        .files       = &rbd_io,
        .files_ctx   = &host,
        .sound       = &sound,
        .environment = (const char *const *)envp,
        .command     = command ? command : "",
    };
    if(!rbd_init(&host))
    {
        printf("Out of memory\n");
        return 1;
    }
    rbd_env(&host, &h.screen);
    rbd_sound(&host, &sound);
    rbd_hw(&host, &h.hw);

    // Frames may take the stack down to 64 KB above its end, which the runtime's own calls keep
    const dos64_pib *pib = dos64_get_pib();
    rbx_host         rt  = {
        .ctx         = &host,
        .poll        = poll,
        .brk         = brk,
        .stack_limit = (uintptr_t)pib->stack + 65536,
    };
    rbx_ctx *x = rbx_new(&img, &h, &rt);
    if(!x)
    {
        rbd_end(&host);
        printf("Out of memory\n");
        return 1;
    }
    rbs_console *console = rbi_console(rbx_machine(x));
    rbd_attach(&host, console);
    rbd_attach_hw(&host, rbi_hw(rbx_machine(x)));
    rbi_status status = rbx_run(x);
    int        code   = 0;
    if(status == RBI_ERROR)
    {
        const rbir_stmt *s        = &img.ir->stmts[rbx_stmt(x)];
        bool             mid_line = rbs_pos(console) > 1;
        rbd_end(&host);
        if(mid_line) printf("\n");
        const char *message = rbi_error_text(rbx_error(x));
        if(s->proc < img.nprocs && img.procs[s->proc][0])
            printf("%s in line %u of %s in %s\n", message, s->line + 1, img.procs[s->proc], img.name);
        else
            printf("%s in line %u of %s\n", message, s->line + 1, img.name);
        code = 1;
    }
    else
        rbd_end(&host);
    rbx_free(x);
    rbx_image_close(&img);
    free(command);
    return code;
}