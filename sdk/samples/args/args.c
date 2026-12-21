// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file args.c
 * @brief A program and what it is given: its command line as typed, its arguments as C splits them, with wildcards
 * expanded as DOS programs expand them themselves, its environment, its own path, and its process information block.
 *
 * Try ARGS one "two words" *.C /X.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

int main(int argc, char **argv)
{
    // The PIB is DOS64's PSP: the program's path, its command line exactly as it was typed, and its environment.
    dos64_pib *pib = dos64_get_pib();

    printf("Program:       %s\n", pib->program);
    printf("Command line: [%s]\n", pib->command_line);
    printf("Process %llu, started by process %llu\n", (unsigned long long)pib->id, (unsigned long long)pib->parent_id);
    printf("Image at %p, %llu bytes; stack of %llu bytes\n", pib->image, (unsigned long long)pib->image_size,
           (unsigned long long)pib->stack_size);

    // The C library splits the command line into argv, as Microsoft C did: quotes group words, \" is a quote.
    printf("\n%d arguments as C gives them:\n", argc);

    for(int i = 0; i < argc; i++) printf("  argv[%d] = [%s]\n", i, argv[i]);

    // COMMAND.COM leaves wildcards to the program, as on DOS: dos64_expand_arguments() turns *.C into the files it
    // matches, and leaves switches, which start with /, as they are.
    char **expanded;
    int    count = dos64_expand_arguments(argc, argv, "/", &expanded);

    if(count >= 0)
    {
        printf("\nWith wildcards expanded, %d:\n", count);

        for(int i = 0; i < count; i++) printf("  [%s]\n", expanded[i]);
    }

    // The environment: NAME=value strings one after the other, ended by an empty one.
    printf("\nEnvironment:\n");

    for(const char *variable = pib->environment; *variable; variable += strlen(variable) + 1)
        printf("  %s\n", variable);

    // getenv() reads the same environment.
    const char *comspec = getenv("COMSPEC");

    printf("\nCOMSPEC is %s\n", comspec ? comspec : "not set");

    return 0;
}