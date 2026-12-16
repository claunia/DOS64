// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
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