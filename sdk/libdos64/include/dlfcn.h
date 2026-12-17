// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dlfcn.h
 * @brief dlopen() and its companions, from the SDK's POSIX shim: DOS64 programs link their DLLs when they are
 * built, so loading one at run time always fails.
 */

#ifndef DOS64_DLFCN_H
#define DOS64_DLFCN_H

#ifdef __cplusplus
extern "C"
{
#endif

#define RTLD_LAZY   0x001
#define RTLD_NOW    0x002
#define RTLD_GLOBAL 0x100
#define RTLD_LOCAL  0x000

    void *dlopen(const char *path, int mode);
    void *dlsym(void *module, const char *name);
    int   dlclose(void *module);
    char *dlerror(void);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DLFCN_H