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
 * @file udfenv.h
 * @brief What libudfread's files take from their surroundings, given without the C library.
 *
 * DOS64's patches make libudfread include this header instead of <stdlib.h> and its own public header. Its memory
 * comes from three functions that the program linking the reader gives: UDF.IFS takes them from the kernel's heap,
 * the unit tests from the C library's. The block copies of <string.h> are the compiler's and the kernel's.
 */

#ifndef DOS64_UDF_UDFENV_H
#define DOS64_UDF_UDFENV_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Zeroed memory of @p size bytes, or NULL. */
    void *udf_env_allocate(size_t size);
    /** @p block, which may be NULL, grown or shrunk to @p size bytes, its contents kept; NULL leaves it as it was. */
    void *udf_env_reallocate(void *block, size_t size);
    /** Gives back @p block, which may be NULL. */
    void  udf_env_free(void *block);

    static inline void *udf_env_allocate_array(size_t count, size_t size)
    {
        if(size && count > SIZE_MAX / size) return NULL;
        return udf_env_allocate(count * size);
    }

    static inline size_t udf_env_length(const char *text)
    {
        size_t length = 0;
        while(text[length]) length++;
        return length;
    }

#ifdef __cplusplus
}
#endif

#define malloc(size)         udf_env_allocate(size)
#define calloc(count, size)  udf_env_allocate_array(count, size)
#define realloc(block, size) udf_env_reallocate(block, size)
#define free(block)          udf_env_free(block)
#define strlen(text)         udf_env_length(text)

// The log levels and partition choices of libudfread's public header, udfread.h, which DOS64 does not take.
#define UDFREAD_PARTITION_FIRST (-1)
#define UDFREAD_PARTITION_LAST  (-2)
#define UDFREAD_LOG_NONE        0
#define UDFREAD_LOG_ERROR       1
#define UDFREAD_LOG_INFO        2
#define UDFREAD_LOG_TRACE       3

#endif  // DOS64_UDF_UDFENV_H