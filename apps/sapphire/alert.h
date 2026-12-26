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
 * @file alert.h
 * @brief The host's alert layout: word wrap, measurement and the icon's decoration (D402).
 *
 * Pure logic, with no lib/sapphire types, so both host.c (which includes the lib headers) and
 * host_api.c (which includes the SDK headers) can include it (D343). The drawing entry points,
 * which do use lib types, are in alert_draw.h.
 */

#ifndef DOS64_SAPPHIRE_ALERT_H
#define DOS64_SAPPHIRE_ALERT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* The alert icons, matching the SDK's SAP_ICON_* (sdk/sapphire/include/sapphire/control.h);
 * host_api.c asserts the two agree. 0 means no icon. */
#define ALERT_ICON_NOTE 1 ///< Make note, and go on.
#define ALERT_ICON_READ 2 ///< Read the text: help.
#define ALERT_ICON_STOP 3 ///< An error.

#define ALERT_MAX_LINES 16 ///< The most lines an alert's text takes.

/** One wrapped line: a slice of the original text. */
typedef struct
{
    size_t off;  ///< Offset in the original text.
    size_t len;  ///< Length; the spaces at a break are left out.
    int    more; ///< Text was cut after this line; the host draws "..." after it.
} alert_line;

/** Measures text in pixels. @p ctx is the measurer's context (a const sap_font * for alert_measure_font). */
typedef int (*alert_measure_fn)(void *ctx, const char *text, size_t len);

/**
 * Splits @p text into lines of at most @p max_width pixels, breaking at explicit newlines and, within
 * a segment, at the last space that fits; a word that alone is too long is hard-broken. At most
 * @p max_lines lines are returned in @p lines; when text remains after the last, its more is set.
 * Returns the line count (0 for an empty text or bad arguments).
 */
int alert_wrap(const char *text, alert_measure_fn measure, void *ctx, int max_width, int max_lines,
               alert_line *lines);

/** The widest line's pixel width, with room for the "..." a cut line draws after it. */
int alert_longest(const alert_line *lines, int count, const char *text, alert_measure_fn measure, void *ctx);

/** The alert icon's decoration, which the host's dialog loop draws after the tree (host.c). */
typedef struct
{
    int icon;        ///< ALERT_ICON_*, or 0 for none.
    int x, y;        ///< Tree-relative position (children draw at the box origin + 8, + line height + 10).
    int size;        ///< The icon box's side in pixels.
    int line_height; ///< The default font's height, for the box origin math.
} alert_icon_decor;

#ifdef __cplusplus
}
#endif

#endif /* DOS64_SAPPHIRE_ALERT_H */
