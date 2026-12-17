// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file glob.h
 * @brief glob() and globfree(), from the SDK's POSIX shim.
 *
 * DOS file systems ignore case, and so does glob(): names are matched without regard to it.
 */

#ifndef DOS64_GLOB_H
#define DOS64_GLOB_H

#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct
    {
        size_t gl_pathc;  ///< Paths matched.
        char **gl_pathv;  ///< The paths, gl_offs null pointers first, and a null pointer after them.
        size_t gl_offs;   ///< With GLOB_DOOFFS, null pointers before the paths.
    } glob_t;

#define GLOB_ERR      0x01  ///< Stop at a directory that cannot be read.
#define GLOB_MARK     0x02  ///< A slash after each directory.
#define GLOB_NOSORT   0x04  ///< Leave the paths in the order found.
#define GLOB_DOOFFS   0x08  ///< Leave gl_offs null pointers before the paths.
#define GLOB_NOCHECK  0x10  ///< Without a match, the pattern itself.
#define GLOB_APPEND   0x20  ///< Add to what an earlier call found.
#define GLOB_NOESCAPE 0x40  ///< A backslash is a character, not an escape.
#define GLOB_TILDE    0x80  ///< Accepted; there are no home directories.

#define GLOB_NOSPACE 1
#define GLOB_ABORTED 2
#define GLOB_NOMATCH 3

    int  glob(const char *pattern, int flags, int (*errfunc)(const char *path, int error), glob_t *found);
    void globfree(glob_t *found);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_GLOB_H