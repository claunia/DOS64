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
 * @file printers.h
 * @brief Network printers: LPTn's output in print jobs on a server's printer share (D266).
 */

#ifndef DOS64_NET_CORE_PRINTERS_H
#define DOS64_NET_CORE_PRINTERS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PRINTERS 3  ///< LPT1 to LPT3.

/** The redirector's side of a printer: a job on the server, begun, written to and ended. */
typedef struct
{
    int64_t (*begin)(void *context, const char *name);
    int64_t (*write)(void *context, const void *data, size_t length);
    void (*end)(void *context);
    void *context;
} printer_job_ops;

/**
 * Makes LPTn, @p index 0 for LPT1, a network printer: 0, or a negated DOS64_E_* code, DOS64_E_INVALID_PARAMETER for a
 * share's name of 260 bytes or more.
 */
int64_t printers_add(int index, const char *unc, const printer_job_ops *ops);

/** Gives LPTn back to its port, its job printed first: 0, or a negated DOS64_E_* code. */
int64_t printers_remove(int index);

/** Whether LPTn is a network printer: its share's name in @p unc, which may be NULL. */
bool printers_network(int index, char *unc, size_t size);

/**
 * Prints @p length bytes for process @p process, whose program is named @p program, beginning a job when there is
 * none: the setup string first, then the bytes, tabs expanded in text mode. The bytes taken, or a negated DOS64_E_*
 * code, the redirector's, when it fails: the job then ends, and the next write begins another.
 */
int64_t printers_write(int index, uint64_t process, const char *program, const void *data, size_t length);

/** Process @p process closed a handle of LPTn's for good: the job it wrote ends. */
void printers_closed(int index, uint64_t process);

/** Process @p process ended: the jobs it wrote end, while jobs are separate. */
void printers_process_ended(uint64_t process);

/** Ends LPTn's job, or every printer's for -1: the server prints it. */
void printers_flush(int index);

/** DOS64_PRINTER_COMBINED or DOS64_PRINTER_SEPARATE; setting SEPARATE prints the jobs begun. */
unsigned printers_jobs(void);
void     printers_set_jobs(unsigned mode);

/** The setup string, sent at the start of each job: its length. */
size_t  printers_setup(int index, char *out, size_t size);
int64_t printers_set_setup(int index, const char *setup, size_t length);

/** DOS64_PRINTER_TEXT or DOS64_PRINTER_BINARY. */
unsigned printers_mode(int index);
int64_t  printers_set_mode(int index, unsigned mode);

/** Forgets every printer: for the tests. */
void printers_reset(void);

#endif  // DOS64_NET_CORE_PRINTERS_H