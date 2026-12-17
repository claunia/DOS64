// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dlfcn.c
 * @brief dlopen() and its companions: DOS64 programs link their DLLs when they are built, so loading one fails.
 */

#include <dlfcn.h>
#include <stdbool.h>

static bool failed;

void *dlopen(const char *path, int mode)
{
    (void)path;
    (void)mode;
    failed = true;
    return 0;
}

void *dlsym(void *module, const char *name)
{
    (void)module;
    (void)name;
    failed = true;
    return 0;
}

int dlclose(void *module)
{
    (void)module;
    return 0;
}

char *dlerror(void)
{
    static char message[] = "DOS64 programs cannot load libraries at run time";

    if(!failed) return 0;

    failed = false;
    return message;
}