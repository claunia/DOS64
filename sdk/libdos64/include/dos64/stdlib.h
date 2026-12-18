// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file stdlib.h
 * @brief DOS64's extensions to <stdlib.h>: what programs took from POSIX's environment functions (D114, D122).
 */

#ifndef DOS64_SDK_STDLIB_H
#define DOS64_SDK_STDLIB_H

#include <stdlib.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * Sets the environment variable @p name to @p value, or removes it when @p value is NULL. Names compare without
     * regard to case, as DOS's do. getenv() sees the change, and so do the programs EXEC runs without an environment
     * of their own. Values getenv() gave before may no longer be valid. Returns 0, or -1 with errno set.
     */
    int dos64_setenv(const char *name, const char *value);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SDK_STDLIB_H