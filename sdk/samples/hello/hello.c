// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file hello.c
 * @brief The first program of the DOS64 SDK: hello, its arguments and its environment through the C library.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int main(int argc, char **argv)
{
    printf("Hello from DOS64!\n");

    for(int i = 0; i < argc; i++) printf("argv[%d] = \"%s\"\n", i, argv[i]);

    const char *path = getenv("PATH");

    printf("PATH is %s\n", path ? path : "not set");

    char *copy = malloc(64);

    snprintf(copy, 64, "%d squared is %d, pi is about %.5f", argc, argc * argc, 3.14159265358979);
    puts(copy);
    free(copy);

    time_t now = time(NULL);
    char   stamp[64];

    strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", gmtime(&now));
    printf("It is %s\n", stamp);

    return argc > 1 && !strcmp(argv[1], "fail") ? 3 : 0;
}