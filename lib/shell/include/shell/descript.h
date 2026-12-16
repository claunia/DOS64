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
 * @file descript.h
 * @brief DESCRIPT.ION: the descriptions of a directory's files, kept in a file of the directory.
 *
 * Each line holds a file's name, then a blank and its description. A name with blanks in it is quoted. Names compare
 * without regard to case.
 */

#ifndef DOS64_SHELL_DESCRIPT_H
#define DOS64_SHELL_DESCRIPT_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Finds @p name's description in the file's @p text (@p length bytes); false when it has none. */
    bool shell_description_find(const char *text, size_t length, const char *name, char *out, size_t size);

    /**
     * Gives the file's text with @p name's description set to @p description, or taken out when that is NULL or
     * empty, in a buffer from malloc (@p result, @p result_length). False when there is no memory.
     */
    bool shell_description_set(const char *text, size_t length, const char *name, const char *description,
                               char **result, size_t *result_length);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_DESCRIPT_H