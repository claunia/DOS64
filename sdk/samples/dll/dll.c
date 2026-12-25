// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dll.c
 * @brief A program and a DLL of its own, DLLDEMO.DLL: functions imported by name and by ordinal, a variable of the
 * DLL's read and written by the program, a variable of the program's written by the DLL, and the DLL's entry point
 * told of the program's start and end.
 *
 * DOS64 loads the DLLs a program imports from as it starts the program, and only then: there is no loading of a DLL
 * while a program runs. DLL.EXE is linked with DLLDEMO.DLL's import library, which names the DLL and its exports.
 */

#include <stdio.h>

#include <dos64.h>

// The DLL's functions are called as any others; the import library sends the calls through the import table, which
// DOS64 fills as it loads the DLL. dlldemo_secret is imported by its ordinal, 2, as the DLL exports it by no name.
int  dlldemo_add(int a, int b);
int  dlldemo_secret(void);
void dlldemo_share(int *total);

// A variable is imported with __declspec(dllimport): the program reaches it through its address in the import table.
__declspec(dllimport) extern int dlldemo_calls;

/** The program's own variable, which the DLL adds to. */
static int total;

int main(void)
{
    printf("DLL: main() starts, after the DLL's entry point\n");

    // The DLL is loaded already: DOS64 lists it among the program's modules, after the program.
    dos64_module_info module;

    for(uint64_t i = 0; dos64_get_module_info(i, &module) >= 0; i++)
        if(module.kind == DOS64_MODULE_DLL && !dos64_stricmp(module.name, "DLLDEMO.DLL"))
            printf("DLL: %s is loaded, %llu KB of it\n", module.name, (unsigned long long)(module.bytes >> 10));

    dlldemo_share(&total);
    printf("DLL: dlldemo_add(2, 3), by name, gives %d\n", dlldemo_add(2, 3));
    printf("DLL: dlldemo_add(10, 20) gives %d\n", dlldemo_add(10, 20));
    printf("DLL: the function of ordinal 2 gives %d\n", dlldemo_secret());

    // The DLL's variable, and the program's that the DLL changed.
    printf("DLL: the DLL's dlldemo_calls is %d; the program's total, which the DLL added to, is %d\n", dlldemo_calls,
           total);
    dlldemo_calls = 100;
    printf("DLL: dlldemo_calls set to 100 by the program\n");
    printf("DLL: main() ends; the DLL hears of it next\n");
    fflush(stdout);

    return 0;
}