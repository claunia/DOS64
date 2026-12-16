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
 * @file command.h
 * @brief COMMAND.COM, the 4DOS-compatible shell of DOS64: what its parts share.
 *
 * Written for DOS64 from 4DOS's documentation and behaviour; the 4DOS sources are only read, for its commands and
 * switches (decision D032). The line parser, redirection and variable expansion are lib/shell's.
 */

#ifndef DOS64_COMMAND_COMMAND_H
#define DOS64_COMMAND_COMMAND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <shell/parse.h>

#define LINE_MAX_BYTES 4096
#define PATH_BYTES     260

/** What the shell knows while it runs. */
typedef struct
{
    shell_syntax syntax;
    int          exit_code;      ///< %?: of the last program.
    int          internal_code;  ///< %_?: of the last internal command.
    bool         exiting;        ///< EXIT was given.
    bool         permanent;      ///< /P: EXIT does not end this shell.
    unsigned     eval_min;       ///< The fewest decimals @EVAL shows.
    unsigned     eval_max;       ///< The most decimals @EVAL shows.
} shell_state;

extern shell_state shell;

// ----- Output: to standard output or error, with LF made CR LF, as DOS files have it.

void out_write(const char *text, size_t length);
void out_print(const char *format, ...) __attribute__((format(printf, 1, 2)));
void err_print(const char *format, ...) __attribute__((format(printf, 1, 2)));

// ----- The environment, which programs get a copy of.

void        env_init(char **envp);
const char *env_get(const char *name, size_t length);
bool        env_set(const char *name, size_t length, const char *value);
const char *env_block(void);
void        env_list(void);

// ----- Running commands.

/** Runs a line: parses it and runs its tree. The exit code of what ran last. */
int run_line(const char *line);

/** Runs a line whose variables were already expanded, such as IF's command. */
int run_expanded(const char *line);

/** Finds a program as 4DOS does: as given, or in the current directory then along PATH, with .COM, .EXE, .BTM, .BAT. */
bool find_program(const char *name, char *path, size_t size);

/** The prompt, from PROMPT or $P$G. */
void show_prompt(void);

// ----- Internal commands.

/** An internal command: it gets what followed its name, with its blanks before it removed. */
typedef int (*builtin_function)(const char *arguments);

typedef struct
{
    const char      *name;
    builtin_function run;
} builtin;

const builtin *builtin_find(const char *name, size_t length);

// ----- Batch files

/** Runs a batch file; without @p call, one run from another takes its place, as DOS does. */
int      batch_run(const char *path, const char *arguments, bool call);
bool     batch_active(void);
bool     batch_echo(void);
void     batch_set_echo(bool on);
bool     batch_parameter(unsigned n, char *out, size_t size);
unsigned batch_parameter_count(void);

bool batch_has_label(const char *name);

/** A variable of the running GOSUB, which masks the environment's; NULL when there is none. */
const char *batch_variable(const char *name, size_t length);

extern const builtin batch_builtins[];

// ----- Conditions

/** Evaluates an IF condition; false after saying why when it is not valid. @p used: where the rest starts. */
bool     conditional_evaluate(const char *text, bool *result, size_t *used);
bool     conditional_skipping(void);
bool     conditional_command(const char *text);
unsigned conditional_depth(void);
void     conditional_unwind(unsigned to);

extern const builtin conditional_builtins[];

// ----- Directories

extern const builtin directory_builtins[];

// ----- Variable functions

bool function_call(const char *name, size_t length, const char *arguments, char *out, size_t size);

/** Splits arguments at blanks, quotes grouping, into @p argv (@p max of them), in @p storage. The count. */
int split_arguments(const char *text, char *storage, size_t size, char **argv, int max, bool strip_quotes);

#endif  // DOS64_COMMAND_COMMAND_H