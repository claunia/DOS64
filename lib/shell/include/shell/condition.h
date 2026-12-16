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
 * @file condition.h
 * @brief The conditions of 4DOS's IF, IFF and @IF.
 *
 * A condition is a string or number comparison (EQ or ==, NE or !=, LT, LE, GT, GE) or a status test (DEFINED,
 * EXIST, ISDIR or DIREXIST, ISALIAS, ISFUNCTION, ISINTERNAL, ISLABEL, ERRORLEVEL), optionally negated with NOT.
 * Conditions combine with .AND., .OR. and .XOR., read from left to right, and parentheses group them when they hold a
 * combination. The comparisons are numeric when both sides are numbers, and otherwise compare text without regard to
 * case. As in MS-DOS, == and != need no blanks around them.
 */

#ifndef DOS64_SHELL_CONDITION_H
#define DOS64_SHELL_CONDITION_H

#include <stdbool.h>
#include <stddef.h>

#include <shell/parse.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** What a condition asks the shell; each name comes terminated, without its quotes. NULL ones are false. */
    typedef struct
    {
        void *context;
        bool (*defined)(void *context, const char *name);
        bool (*exist)(void *context, const char *path);
        bool (*is_directory)(void *context, const char *path);
        bool (*is_alias)(void *context, const char *name);
        bool (*is_function)(void *context, const char *name);
        bool (*is_internal)(void *context, const char *name);
        bool (*is_label)(void *context, const char *name);
        int (*errorlevel)(void *context);
    } shell_tests;

    /**
     * Evaluates the condition at the start of @p text into @p result. @p used receives where what follows it, such
     * as IF's command, begins. SHELL_EMPTY when a test or comparison lacks a part, SHELL_UNBALANCED when a
     * parenthesis is not closed.
     */
    shell_status shell_condition(const char *text, size_t length, const shell_tests *tests, bool *result, size_t *used);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_CONDITION_H