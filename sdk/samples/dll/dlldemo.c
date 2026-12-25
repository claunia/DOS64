// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dlldemo.c
 * @brief DLLDEMO.DLL, the DLL of the DLL sample: functions exported by name and by ordinal alone, a variable the
 * program reads and writes, a variable of the program's that the DLL is given, and an entry point told of the
 * program's start and end.
 *
 * dlldemo.def lists the exports. DOS64 loads a DLL when the program that imports from it starts, from the program's
 * directory, \DOS64 or the PATH, a copy of its own for each program, and frees it when the program ends.
 */

#include <stdio.h>

/** Exported as data: the program's references to it reach this very variable, through its import. */
int dlldemo_calls;

/** A variable of the program's, which the program hands to the DLL. */
static int *program_total;

/** Exported by name and ordinal 1. */
int dlldemo_add(int a, int b)
{
    dlldemo_calls++;

    // The DLL writes the program's own variable, through the pointer it was given.
    if(program_total) *program_total += a + b;

    return a + b;
}

/** Exported by ordinal 2 alone: the DLL's export table has no name for it. */
int dlldemo_secret(void)
{
    dlldemo_calls++;

    return 42;
}

/** Exported by name and ordinal 3: keeps a pointer to the program's variable. */
void dlldemo_share(int *total)
{
    dlldemo_calls++;
    program_total = total;
}

/**
 * The DLL's entry point, as Windows has it: DOS64 calls it with @p reason 1 when the program starts, before its
 * main(), and with 0 when the program ends, after its exit handlers. Returning 0 at the start would refuse it, and the
 * program would not run. The DLL has a C library of its own, whose output is flushed here, for the program's to follow.
 */
int DllMain(void *module, unsigned reason, void *reserved)
{
    (void)reserved;

    if(reason == 1)
        printf("DLLDEMO: told of the program's start; the DLL is at %p\n", module);
    else
        printf("DLLDEMO: told of the program's end, after %d calls\n", dlldemo_calls);

    fflush(stdout);

    return 1;
}