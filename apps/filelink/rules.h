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
 * @file rules.h
 * @brief FILELINK's rules for names, dates and ports, which do not touch the disk or the cable.
 */

#ifndef FILELINK_RULES_H
#define FILELINK_RULES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define FL_DATE_MDY 0  ///< The orders of a date's numbers, as the country has them.
#define FL_DATE_DMY 1
#define FL_DATE_YMD 2

    /** DOS's packed date and time. */
    uint16_t fl_pack_date(unsigned year, unsigned month, unsigned day);
    uint16_t fl_pack_time(unsigned hour, unsigned minute, unsigned second);

    /**
     * /D's date: three numbers apart by /, . or -, in the country's order. A year of two digits is 19xx from 80 and
     * 20xx below; years run from 1980 to 2099. False when it is not a date.
     */
    bool fl_parse_date(const char *text, int order, uint16_t *packed);

    /** Whether @p name has a wildcard. */
    bool fl_wild(const char *name);

    /**
     * COPY's renaming: @p name, a file's 8.3 name, as @p pattern says: ? keeps the name's character, * the rest of the
     * name's part, and anything else takes its place. "*.*" or an empty pattern keep the name.
     */
    void fl_rename(const char *pattern, const char *name, char *out, size_t size);

    /**
     * Where a file the sender found in @p directory goes below the destination: @p directory less the characters of
     * the sender's @p root, and the \ after them, as DR DOS's FILELINK takes it. Empty for the root itself.
     */
    const char *fl_below(const char *root, const char *directory);

    /** /U: whether a file of @p date and @p time is newer than the copy of @p old_date and @p old_time. */
    bool fl_newer(uint16_t date, uint16_t time, uint16_t old_date, uint16_t old_time);

    /** Whether @p baud is one FILELINK sends at; its abbreviations (96 for 9600, 115 for 115200) are taken. */
    bool fl_baud(unsigned long *baud);

    /**
     * Reads "COMn" or "COMn:baud", in either case. @p baud is kept without a baud. 0 when the text is no port, -1
     * when its baud is not one FILELINK sends at, 1 when it is good.
     */
    int fl_parse_port(const char *text, unsigned *port, unsigned long *baud);

    /** @p value with the country's thousands separator: 1,234,567. */
    void fl_thousands(uint64_t value, char separator, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif