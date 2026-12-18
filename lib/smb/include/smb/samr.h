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
 * @file samr.h
 * @brief SAMR's password change (MS-SAMR 3.1.5.10.3), for NET PASSWORD: SamrUnicodeChangePasswordUser2.
 *
 * The new password goes encrypted with RC4 under the old one's NT hash, and the old hash encrypted with DES under the
 * new one's, so that neither crosses the network in the clear.
 */

#ifndef DOS64_SMB_SAMR_H
#define DOS64_SMB_SAMR_H

#include <smb/rpc.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SMB_STATUS_WRONG_PASSWORD       0xC000006Au
#define SMB_STATUS_PASSWORD_RESTRICTION 0xC000006Cu  ///< Too short, too simple, or changed too recently.

#define SMB_PASSWORD_MAX 256  ///< UTF-16 units of a password, at most.

    /** SAMR 1.0, the security account manager. */
    extern const smb_rpc_interface smb_rpc_samr;

    /**
     * Changes @p user's password on the server the client is connected to, "NAME" without backslashes, with
     * @p buffer, @p size bytes, for the request and the response.
     */
    smb_status smb_change_password(smb_client *client, const char *server, const char *user, const char *old_password,
                                   const char *new_password, uint8_t *buffer, size_t size);

    /// The stubs, for the tests.

    /** MS-SAMR 2.2.11.1.1: @p hash encrypted with DES under the two halves of @p key, 7 bytes each. */
    void smb_samr_encrypt_hash(const uint8_t hash[16], const uint8_t key[16], uint8_t out[16]);

    /**
     * SamrUnicodeChangePasswordUser2's request stub, with @p random's 512 bytes before the new password: its length,
     * or 0 when @p size is too small or a password too long.
     */
    size_t smb_samr_change_password_request(const char *user, const char *old_password, const char *new_password,
                                            const uint8_t random[512], uint8_t *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SMB_SAMR_H