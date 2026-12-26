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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file clipboard.h
 * @brief The host's clipboard: the same information in several named formats at once (D402).
 *
 * Pure logic, with no lib/sapphire types, so both host.c and host_api.c (which includes the SDK
 * headers) can include it (D343). A copy replaces the clipboard; the copying program then offers its
 * data in one or more formats, each named (MIME-style, as "text/plain"), and the receiving program
 * lists the formats and takes the first its own order of preference supports.
 */

#ifndef DOS64_SAPPHIRE_CLIPBOARD_H
#define DOS64_SAPPHIRE_CLIPBOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define CLIPBOARD_MAX_FORMATS 8          ///< The most formats one copy holds.
#define CLIPBOARD_NAME_MAX 64            ///< A format name's longest length, with the terminator.
#define CLIPBOARD_MAX_SIZE (64 * 1024)   ///< The most bytes one format holds.

/** One offered format: its name and a copy of its data. */
typedef struct
{
    char     name[CLIPBOARD_NAME_MAX];
    uint8_t *data;
    size_t   size;
} clipboard_format;

/** The clipboard: the formats one copy holds, in offer order. */
typedef struct
{
    clipboard_format formats[CLIPBOARD_MAX_FORMATS];
    int              count;
} clipboard;

/** Empties @p c, freeing every format's data. */
void clipboard_clear(clipboard *c);

/**
 * Offers @p data under @p name, copying it: a format of the same name is replaced, a new one is
 * appended while the clipboard has room. Returns false when the name is bad (empty, too long, or with
 * characters outside the printable ASCII), the size is out of range (zero, or over CLIPBOARD_MAX_SIZE),
 * the clipboard is full, or memory runs out.
 */
bool clipboard_offer(clipboard *c, const char *name, const void *data, size_t size);

/** The number of formats offered. */
int clipboard_count(const clipboard *c);

/** Format @p index's name, in offer order, or NULL when out of range. */
const char *clipboard_name(const clipboard *c, int index);

/**
 * The named format's full size in bytes, 0 when not offered (names match without case, as MIME
 * types do). When @p buffer is not NULL, copies up to @p size bytes of the data into it; the return
 * is always the full size, so a caller sizes its buffer with a first call of NULL, 0.
 */
size_t clipboard_get(const clipboard *c, const char *name, void *buffer, size_t size);

/* The host's own clipboard, one for every program SAPPHIRE runs, so a copy in one program pastes in
 * another (D402). The wrappers hold the store; host_api.c's table entries call them. */
void        host_clipboard_clear(void);
bool        host_clipboard_offer(const char *name, const void *data, int size);
int         host_clipboard_count(void);
const char *host_clipboard_name(int index);
int         host_clipboard_get(const char *name, void *buffer, int size);

#ifdef __cplusplus
}
#endif

#endif /* DOS64_SAPPHIRE_CLIPBOARD_H */
