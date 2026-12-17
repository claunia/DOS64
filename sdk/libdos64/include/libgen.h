// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file libgen.h
 * @brief basename() and dirname(), from the SDK's POSIX shim: they know DOS paths, with drive letters and both '/'
 * and '\' as separators.
 */

#ifndef DOS64_LIBGEN_H
#define DOS64_LIBGEN_H

#ifdef __cplusplus
extern "C"
{
#endif

    /** The last name of @p path; may change @p path, and may return a pointer into it or to a static string. */
    char *basename(char *path);

    /** @p path without its last name; may change @p path, and may return a pointer into it or to a static string. */
    char *dirname(char *path);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_LIBGEN_H