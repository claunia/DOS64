// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file child.c
 * @brief Running other programs, as INT 21h AH=4Bh did: a child given an environment of its own, a child whose
 * output goes to a file, and how each ended.
 *
 * CHILD runs COMMAND.COM's SET with an environment of two variables, then its VER with the output in CHILD.OUT, which
 * it shows. CHILD program [arguments] runs that program instead, as it is.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

/** Shows how the last child ended: dos64_exec() gives the exit code with how it ended in bits 8 to 15. */
static void show_end(const char *what, int64_t result)
{
    static const char *const endings[] = {"normally", "by Ctrl+C", "by a critical error", "staying resident",
                                          "by an exception"};

    if(result < 0)
    {
        printf("%s could not run: error %lld\n", what, (long long)-result);
        return;
    }

    unsigned code = (unsigned)(result & 0xFF), ending = (unsigned)(result >> 8 & 0xFF);

    printf("%s ended %s, with exit code %u\n", what, ending < 5 ? endings[ending] : "somehow", code);
}

int main(int argc, char **argv)
{
    const char *shell = getenv("COMSPEC");

    if(!shell) shell = "C:\\COMMAND.COM";

    if(argc > 1)
    {
        // The rest of the command line, after the program's name, as the child takes it.
        const char *line = dos64_get_pib()->command_line;

        while(*line == ' ') line++;

        line += strlen(argv[1]);
        show_end(argv[1], dos64_exec(argv[1], line, NULL, 0));
        return 0;
    }

    // A child's environment: NAME=value strings, each ending with a zero byte, then an empty one. NULL would give it a
    // copy of this program's.
    static const char environment[] = "GREETING=Hello from CHILD\0COLOUR=blue\0";

    printf("COMMAND /C SET, with an environment of its own:\n");
    show_end("SET", dos64_exec(shell, "/C SET", environment, 0));

    // Its output to a file: standard output, handle 1, is made the file's for the child, which inherits it, then put
    // back. dos64_redirect() is what DOS's function 46h, "force duplicate handle", was.
    int64_t file = dos64_create("CHILD.OUT", 0);

    if(file < 0)
    {
        printf("Cannot create CHILD.OUT: error %lld\n", (long long)-file);
        return 1;
    }

    fflush(stdout);

    int64_t saved = dos64_duplicate(DOS64_STDOUT);

    dos64_redirect(file, DOS64_STDOUT);

    int64_t result = dos64_exec(shell, "/C VER", NULL, 0);

    dos64_redirect(saved, DOS64_STDOUT);
    dos64_close(saved);

    printf("\nCOMMAND /C VER, its output in CHILD.OUT:\n");
    show_end("VER", result);

    // What it wrote.
    char    text[512];
    int64_t length;

    dos64_seek(file, 0, DOS64_SEEK_SET);
    printf("CHILD.OUT holds:\n");

    while((length = dos64_read(file, text, sizeof(text))) > 0) fwrite(text, 1, (size_t)length, stdout);

    dos64_close(file);
    dos64_delete("CHILD.OUT");

    return 0;
}