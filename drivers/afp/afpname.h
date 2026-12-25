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
 * @file afpname.h
 * @brief Names as AFP servers spell them, from and to the UTF-8 of DOS64's interfaces (D398).
 *
 * AFP 3's names are UTF-8, decomposed as HFS Plus keeps them, which DOS64's precomposed names are turned into going
 * out and from coming in; AFP 2's are Long Names of at most 31 bytes in the Macintosh encoding nearest the code page.
 */

#ifndef DOS64_AFP_AFPNAME_H
#define DOS64_AFP_AFPNAME_H

#include "afpcall.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define AFP_E_BAD_NAME 0x20012  ///< A name the server's encoding cannot hold, or malformed UTF-8.

#define AFP_NAME_CHARACTERS_MAX 255  ///< An AFP 3 name, in characters.

    /**
     * Sets the names of @p client for DOS code page @p codepage: AFP 2's encoding, the Macintosh encoding nearest it,
     * and AFP 3's text encoding hint, that encoding's number; @p dbcs is the code page's pairs, or NULL for those
     * registered.
     */
    void afp_client_set_codepage(afp_client *client, uint16_t codepage, const nls_dbcs *dbcs);

    /**
     * The server's spelling of @p name, UTF-8 of @p length bytes, into @p out of @p size bytes, terminated:
     * AFP_E_NAME_TOO_LONG past 255 characters on AFP 3 or 31 bytes on AFP 2, AFP_E_BAD_NAME for a character the
     * encoding lacks. @p out_length gets its length.
     */
    int32_t afp_name_from_utf8(const afp_client *client, const char *name, size_t length, char *out, size_t size,
                               size_t *out_length);

    /**
     * The UTF-8 of a name as the server spells it, @p length bytes, into @p out of @p size bytes, terminated, composed:
     * AFP_E_BAD_NAME when it is malformed or holds a character UTF-8 cannot give back to the server as it was,
     * AFP_E_NAME_TOO_LONG when it does not fit.
     */
    int32_t afp_name_to_utf8(const afp_client *client, const char *name, size_t length, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_AFP_AFPNAME_H