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
 * standard input, output and error are files, its exit code and how each ended.
 *
 * CHILD runs COMMAND.COM's SET with an environment of two variables, then runs itself again as CHILD /UPPER, its
 * standard input read from CHILD.IN, its output written to CHILD.OUT and its errors to CHILD.ERR, and shows what each
 * wrote, its exit code and how it ended. CHILD program [arguments] runs that program instead, as it is.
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

/** Shows what a file the child wrote holds, then closes and deletes it. */
static void show_file(const char *name, int64_t file)
{
    char    text[512];
    int64_t length;

    dos64_seek(file, 0, DOS64_SEEK_SET);
    printf("%s holds:\n", name);

    while((length = dos64_read(file, text, sizeof(text))) > 0) fwrite(text, 1, (size_t)length, stdout);

    dos64_close(file);
    dos64_delete(name);
}

/**
 * CHILD /UPPER, the child: copies its standard input to its standard output in capitals, says on its standard error
 * how many lines it copied, and ends with code 7. It knows nothing of the files its handles are.
 */
static int upper(void)
{
    char line[256];
    int  lines = 0;

    while(fgets(line, sizeof(line), stdin))
    {
        for(char *c = line; *c; c++)
            if(*c >= 'a' && *c <= 'z') *c = (char)(*c - 'a' + 'A');

        fputs(line, stdout);
        lines++;
    }

    fprintf(stderr, "CHILD /UPPER copied %d lines, ending with code 7\n", lines);

    return 7;
}

int main(int argc, char **argv)
{
    const char *shell = getenv("COMSPEC");

    if(!shell) shell = "C:\\COMMAND.COM";

    if(argc > 1 && !dos64_stricmp(argv[1], "/UPPER")) return upper();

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

    // The child's standard handles made files: each handle is made the file's for the child, which inherits the
    // handles as they are when it starts, then put back. dos64_redirect() is DOS's function 46h, "force duplicate
    // handle"; dos64_duplicate() keeps the handle as it was, as function 45h did.
    static const char text[] = "the first line\r\nthe second line\r\nthe third line\r\n";
    int64_t           in     = dos64_create("CHILD.IN", 0);

    if(in < 0)
    {
        printf("Cannot create CHILD.IN: error %lld\n", (long long)-in);
        return 1;
    }

    dos64_write(in, text, sizeof(text) - 1);
    dos64_seek(in, 0, DOS64_SEEK_SET);

    int64_t out = dos64_create("CHILD.OUT", 0), err = dos64_create("CHILD.ERR", 0);

    fflush(stdout);

    int64_t saved[3];

    for(int handle = 0; handle < 3; handle++) saved[handle] = dos64_duplicate(handle);

    dos64_redirect(in, DOS64_STDIN);
    dos64_redirect(out, DOS64_STDOUT);
    dos64_redirect(err, DOS64_STDERR);

    // The program's own path is in its PIB.
    int64_t result = dos64_exec(dos64_get_pib()->program, "/UPPER", NULL, 0);

    for(int handle = 0; handle < 3; handle++)
    {
        dos64_redirect(saved[handle], handle);
        dos64_close(saved[handle]);
    }

    printf("\nCHILD /UPPER, reading CHILD.IN, writing CHILD.OUT and CHILD.ERR:\n");
    show_end("CHILD /UPPER", result);

    // dos64_return_code() gives the same as dos64_exec() did, as INT 21h AH=4Dh did after AH=4Bh.
    printf("dos64_return_code() gives %04llX\n", (unsigned long long)dos64_return_code());
    show_file("CHILD.OUT", out);
    show_file("CHILD.ERR", err);
    dos64_close(in);
    dos64_delete("CHILD.IN");

    return 0;
}