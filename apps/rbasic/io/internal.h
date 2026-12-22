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
 * @file internal.h
 * @brief What the files of RBASIC's io part share: finding a file number, its bytes, and names as C strings.
 */

#ifndef RBASIC_IO_INTERNAL_H
#define RBASIC_IO_INTERNAL_H

#include "common/errors.h"
#include "io/io.h"

#define RBIO_EOF      0x1A  ///< ^Z, which ends a text file
#define RBIO_NO_WIDTH 255   ///< WIDTH # of 255: lines without a limit

/** The open file of a number: Bad file name or number when it is out of range or not open. */
int rbio_get_file(rbio *io, int number, rbio_file **f);

/** A string as a C string, in @p buf of @p size bytes: Bad file name when it holds a NUL or does not fit. */
int rbio_cstr(const rbrt_str *s, char *buf, size_t size);

/** Whether a name has a wildcard. */
bool rbio_wild(const char *name);

/** Writes the cached bytes a file has changed. */
int rbio_flush(rbio *io, rbio_file *f);

/** The size of a file, with what it has not written yet. */
int rbio_size(rbio *io, rbio_file *f, uint64_t *size);

/** Reads and writes bytes at a position, past the cache (GET, PUT and BINARY's INPUT$). */
int rbio_read_at(rbio *io, rbio_file *f, uint64_t pos, void *buf, size_t len, size_t *got);
int rbio_write_at(rbio *io, rbio_file *f, uint64_t pos, const void *buf, size_t len);

/**
 * The next byte of a file read as text (INPUT #, LINE INPUT #, INPUT$ of a sequential file, a device or a record
 * buffer), without taking it: -1 at its end, which ^Z also is when @p text.
 */
int  rbio_peek(rbio *io, rbio_file *f, bool text, int *c);
/** Takes the byte rbio_peek gave. */
void rbio_take(rbio_file *f);
/** Whether PRINT # and INPUT # work on the record buffer: a RANDOM file, not a device. */
bool rbio_buffered(const rbio_file *f);
/** The error reading past the end gives: Field overflow in a record buffer, Input past end of file elsewhere. */
int  rbio_past_end(const rbio_file *f);

/** Writes bytes as PRINT # and WRITE # do, keeping the column. */
int rbio_out(rbio *io, rbio_file *f, const void *data, size_t len);

/** Whether a mode reads or writes text: the errors the statements give otherwise. */
int rbio_check_output(const rbio_file *f);
int rbio_check_input(const rbio_file *f);

#endif