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
 * @file afpname.c
 * @brief Names as AFP servers spell them: AFP 3's decomposed UTF-8 and AFP 2's Long Names (D398).
 */

#include "afpname.h"

#include <base/string.h>
#include <nls/codepage.h>
#include <nls/macencoding.h>
#include <nls/normalize.h>
#include "afpproto.h"

/** AFP 2's encoding: the client's, or Mac Roman. */
static const nls_mac_encoding *encoding(const afp_client *client)
{ return client->mac ? client->mac : nls_mac_encoding_find(0); }

void afp_client_set_codepage(afp_client *client, uint16_t codepage, const nls_dbcs *dbcs)
{
    client->mac           = nls_mac_encoding_for_codepage(codepage);
    client->encoding_hint = client->mac->number;
    client->dbcs          = dbcs;
}

/** Characters of UTF-8 text, or (size_t)-1 when it is malformed. */
static size_t characters(const char *text, size_t length)
{
    size_t count = 0;

    for(size_t position = 0; position < length; count++)
    {
        uint32_t character;
        size_t   bytes = nls_utf8_decode(text + position, length - position, &character);

        if(bytes == 0) return (size_t)-1;
        position += bytes;
    }

    return count;
}

int32_t afp_name_from_utf8(const afp_client *client, const char *name, size_t length, char *out, size_t size,
                           size_t *out_length)
{
    if(client->version >= AFP_VERSION_3_0)
    {
        size_t count = characters(name, length);

        if(count == (size_t)-1) return AFP_E_BAD_NAME;
        if(count > AFP_NAME_CHARACTERS_MAX) return AFP_E_NAME_TOO_LONG;

        size_t decomposed = nls_utf8_decompose(name, length, out, size < AFP_NAME_MAX + 1 ? size : AFP_NAME_MAX + 1);

        if(decomposed == (size_t)-1) return AFP_E_NAME_TOO_LONG;
        *out_length = decomposed;
        return AFP_NO_ERR;
    }

    // AFP 2: a Long Name in the Macintosh encoding.
    const nls_mac_encoding *mac       = encoding(client);
    char                    bytes[2]  = {0};
    size_t                  converted = nls_mac_from_utf8(mac, client->dbcs, name, length, out, size);

    if(converted == (size_t)-1)
    {
        // A character the encoding lacks, or a name too long for the buffer.
        for(size_t position = 0; position < length;)
        {
            uint32_t character;
            size_t   used = nls_utf8_decode(name + position, length - position, &character);

            if(used == 0 || nls_mac_encode(mac, client->dbcs, character, bytes) == 0) return AFP_E_BAD_NAME;
            position += used;
        }
        return AFP_E_NAME_TOO_LONG;
    }
    if(converted > AFP_LONG_NAME_MAX) return AFP_E_NAME_TOO_LONG;
    *out_length = converted;
    return AFP_NO_ERR;
}

int32_t afp_name_to_utf8(const afp_client *client, const char *name, size_t length, char *out, size_t size)
{
    if(client->version >= AFP_VERSION_3_0)
    {
        size_t composed = nls_utf8_compose(name, length, out, size);

        if(composed != (size_t)-1) return AFP_NO_ERR;
        return characters(name, length) == (size_t)-1 ? AFP_E_BAD_NAME : AFP_E_NAME_TOO_LONG;
    }

    const nls_mac_encoding *mac = encoding(client);

    for(size_t i = 0; i < length; i++)
        if(name[i] == 0) return AFP_E_BAD_NAME;
    if(nls_mac_to_utf8(mac, client->dbcs, name, length, out, size) != (size_t)-1) return AFP_NO_ERR;

    // An undefined character, or a name too long for the buffer.
    for(size_t position = 0; position < length;)
    {
        uint32_t character;

        position += nls_mac_decode(mac, client->dbcs, name + position, length - position, &character);
        if(character == NLS_REPLACEMENT_CHARACTER) return AFP_E_BAD_NAME;
    }
    return AFP_E_NAME_TOO_LONG;
}