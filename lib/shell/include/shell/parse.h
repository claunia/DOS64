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
 * @file parse.h
 * @brief The 4DOS command line parser: separators, conditions, pipes and groups.
 *
 * A line becomes a tree of commands. Commands keep their text as typed, with variables, quotes and escapes in it: 4DOS
 * expands variables just before each command runs, so a command can use what the one before it set. Portable C:
 * COMMAND.COM and the host tests both build it.
 */

#ifndef DOS64_SHELL_PARSE_H
#define DOS64_SHELL_PARSE_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The characters with a meaning of their own, which 4DOS.INI can change. */
    typedef struct
    {
        char separator;  ///< CommandSep: ^ in 4DOS.
        char escape;     ///< EscapeChar: Ctrl-X in 4DOS.
        char parameter;  ///< ParameterChar: & in 4DOS, as in %&.
        bool no_quotes;  ///< SETDOS /X-7: double and back quotes are plain characters that protect nothing.
    } shell_syntax;

    /** 4DOS's defaults. */
    void shell_syntax_default(shell_syntax *syntax);

    typedef enum
    {
        SHELL_COMMAND,   ///< One command: its text.
        SHELL_SEQUENCE,  ///< left, then right: the separator.
        SHELL_AND,       ///< left, then right if left succeeded: &&.
        SHELL_OR,        ///< left, then right if left failed: ||.
        SHELL_PIPE,      ///< left's output into right: | (with errors: |&).
        SHELL_GROUP,     ///< ( body ), with what follows the ) in text, such as redirection.
    } shell_kind;

    typedef struct shell_node
    {
        shell_kind         kind;
        struct shell_node *left;
        struct shell_node *right;
        struct shell_node *body;
        const char        *text;  ///< Into the line, not terminated; trimmed of blanks.
        size_t             length;
        bool               pipe_errors;  ///< |&: standard error goes down the pipe too.
    } shell_node;

    typedef enum
    {
        SHELL_OK,
        SHELL_UNBALANCED,  ///< A ( or a quote is not closed, or a ) was never opened.
        SHELL_EMPTY,       ///< A separator, condition or pipe without a command on one side.
        SHELL_TOO_COMPLEX  ///< More nodes than were given room for.
    } shell_status;

    /**
     * Parses a line into a tree built in @p nodes, @p capacity of them, rooted at @p root. An empty line gives a NULL
     * root. The tree points into the line, which must outlive it.
     */
    shell_status shell_parse(const char *line, size_t length, const shell_syntax *syntax, shell_node *nodes,
                             size_t capacity, shell_node **root);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SHELL_PARSE_H