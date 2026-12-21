// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dbcsfile.h
 * @brief Reading DBCS.SYS from a file, for programs that convert short names and labels themselves.
 *
 * Programs that link lib/fs (CHKDSK, SCANDISK, FORMAT, SYS) read volumes themselves rather than through the kernel,
 * so they need the pairs of a double-byte code page registered as the kernel has them (D056). Hosted: it uses the C
 * library's files and memory, which the kernel lacks, so it is not in the kernel's lib/nls.
 */

#ifndef DOS64_NLS_DBCSFILE_H
#define DOS64_NLS_DBCSFILE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * Reads the DBCS.SYS at @p path and registers the pairs of @p codepage (nls_dbcs_register), keeping the file for
     * as long as the program runs. True when they are registered, also when they already were; false when the code
     * page is not a double-byte one, or the file cannot be read or lacks it.
     */
    bool nls_dbcs_load(const char *path, uint16_t codepage);

    /**
     * nls_dbcs_load() with the DBCS.SYS beside the program, whose path is @p program (argv[0]), as DOS64's programs
     * are in \\DOS64 with it; DBCS.SYS in the current directory when @p program has no directory.
     */
    bool nls_dbcs_load_beside(const char *program, uint16_t codepage);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NLS_DBCSFILE_H