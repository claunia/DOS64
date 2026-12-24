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
 * @file vregs.h
 * @brief The debugged program's vector registers as DEBUG writes them: .VR's text, and the lines of the full-screen
 * view's registers pane.
 *
 * Pure formatting of a dos64_debug_vectors, unit tested on the host.
 */

#ifndef DOS64_DEBUG_VREGS_H
#define DOS64_DEBUG_VREGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include <dos64/syscalls.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * Writes .VR's text to @p out: every register @p v has, or with @p name the one it names, in any case: XMMn, YMMn,
     * ZMMn (with its lanes as floats and doubles), STn, MMn, Kn, MXCSR. False for a name of none of them.
     */
    bool vr_print(const dos64_debug_vectors *v, const char *name, FILE *out);

    /** The lines of the registers pane after the general registers, each 23 columns at most: their number. */
    size_t vr_lines(const dos64_debug_vectors *v);

    /** Line @p index of those into @p out of @p size bytes; false past the last. */
    bool vr_line(const dos64_debug_vectors *v, size_t index, char *out, size_t size);

    /** The value of an x87 register's 10 bytes, as near as a double holds it: infinities and NaNs as such. */
    double vr_extended(const uint8_t bytes[10]);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DEBUG_VREGS_H