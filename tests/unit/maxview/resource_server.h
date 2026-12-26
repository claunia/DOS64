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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file resource_server.h
 * @brief Serves a program's compiled resources to the host tests' fake hosts (D344).
 *
 * The host tests of a program link the SDK bindings, which cannot also link lib/sapphire's resource
 * reader — both define sap_resource_data() and sap_resource_string() — so the fake host cannot reuse the
 * reader the real host uses. This server walks the .rsrc section SRSC wrote, in the same directory format
 * lib/sapphire reads, and hands back the payloads and strings the bindings ask for through the api table.
 * Being a second, independent implementation of the format, it also checks SRSC's output: if the walk
 * here and the reader in lib/sapphire disagreed, the VM tests would catch it.
 */

#ifndef MAXVIEW_TEST_RESOURCE_SERVER_H
#define MAXVIEW_TEST_RESOURCE_SERVER_H

#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Loads the .rsrc section binary SRSC wrote (--rsrc) for the tests to serve. Returns false when the
     *  file cannot be read. Call once before any lookup. */
    bool test_resources_open(const char *rsrc_section_path);

    /** The payload (after the SRES header) of the resource of @p type (SAP_RESTYPE_*) and @p number, or
     *  NULL when there is none. Sets @p size to the payload's size. */
    const void *test_resource_data(int type, int number, size_t *size);

    /** The text of string @p string_id in the string table @p table_id, or NULL when there is none. */
    const char *test_resource_string(int table_id, int string_id);

#ifdef __cplusplus
}
#endif

#endif
