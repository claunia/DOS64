// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file fnmatch.h
 * @brief fnmatch(), from the SDK's POSIX shim: the functions DOS64's C library has no specification for.
 */

#ifndef DOS64_FNMATCH_H
#define DOS64_FNMATCH_H

#ifdef __cplusplus
extern "C"
{
#endif

#define FNM_NOMATCH 1

#define FNM_NOESCAPE 0x01  ///< A backslash is a character, not an escape.
#define FNM_PATHNAME 0x02  ///< A slash or backslash is matched only by one.
#define FNM_PERIOD   0x04  ///< A leading period is matched only by one.
#define FNM_CASEFOLD 0x10  ///< Letters match either case.

    /** 0 when @p string matches the shell pattern @p pattern (*, ?, [...]), FNM_NOMATCH otherwise. */
    int fnmatch(const char *pattern, const char *string, int flags);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_FNMATCH_H