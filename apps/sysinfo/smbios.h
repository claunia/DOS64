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
 * @file smbios.h
 * @brief SYSINFO's SMBIOS: the structure table walked, and each structure decoded into a document, from DMTF's SMBIOS
 * reference specification (DSP0134).
 */

#ifndef DOS64_SYSINFO_SMBIOS_H
#define DOS64_SYSINFO_SMBIOS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "doc.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** A structure of the table: its header and formatted area, and its strings after. */
    typedef struct
    {
        uint8_t        type, length;
        uint16_t       handle;
        const uint8_t *data;     ///< The formatted area, the header included.
        const char    *strings;  ///< The strings, each ending with a NUL, the last with two.
        size_t         size;     ///< The whole structure, strings included.
    } smbios_structure;

    /** The table, and the version its entry point gives. */
    typedef struct
    {
        const uint8_t *table;
        size_t         length;
        uint8_t        major, minor;
    } smbios_table;

    /** The structure after @p at, NULL to start: false at the end-of-table structure, or when the table ends. */
    bool smbios_next(const smbios_table *t, smbios_structure *s, size_t *at);

    /** String @p number of a structure, 1 for the first; "" for 0 or one that is not there. */
    const char *smbios_string(const smbios_structure *s, uint8_t number);

    /** The first structure of @p type: false when there is none. */
    bool smbios_find(const smbios_table *t, uint8_t type, smbios_structure *s);

    /** A structure's type as the specification names it, as "Memory Device". */
    const char *smbios_type_name(uint8_t type);

    /** Writes a structure into the document: a heading, and what it holds decoded, or its bytes when unknown. */
    void smbios_decode(const smbios_table *t, const smbios_structure *s, doc *d);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SYSINFO_SMBIOS_H