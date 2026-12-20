// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file stdio.h
 * @brief DOS64's extensions to the C library's streams (D111): what ISO C does not give and programs need, in DOS64's
 * style rather than POSIX's, as MSVC has _fileno() and _fseeki64().
 */

#ifndef DOS64_SDK_STDIO_H
#define DOS64_SDK_STDIO_H

#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A stream over the DOS64 handle @p handle, opened with fopen()'s @p mode; NULL with errno set. */
    FILE *dos64_fdopen(int handle, const char *mode);

    /** The DOS64 handle @p stream reads and writes, for libdos64's calls. */
    int dos64_fileno(FILE *stream);

    /**
     * fseek() with a 64-bit offset, as long has 32 bits in DOS64's ABI: @p origin is SEEK_SET, SEEK_CUR or SEEK_END.
     * Returns 0, or -1 with errno set.
     */
    int dos64_fseek64(FILE *stream, int64_t offset, int origin);

    /** ftell() with a 64-bit result: the position, or -1 with errno set. */
    int64_t dos64_ftell64(FILE *stream);

    /**
     * Puts @p stream in binary mode (@p binary 1) or text mode (0), as MSVC's _setmode() does, after writing what it
     * holds: a program that writes compressed data to stdout, or reads it from stdin, makes them binary (D256).
     * Devices, such as the console, keep their CR LF. Returns 1 when the stream was binary, 0 when it was text.
     */
    int dos64_set_binary(FILE *stream, int binary);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SDK_STDIO_H