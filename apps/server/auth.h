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
 * @file auth.h
 * @brief SERVER.EXE's logons: NTLMv2 (MS-NLMP) in SPNEGO (RFC 4178, MS-SPNG), the server's side.
 *
 * A logon takes two SESSION_SETUPs. The first brings the client's NEGOTIATE_MESSAGE, in a NegTokenInit or bare; the
 * server answers with its CHALLENGE_MESSAGE, in a NegTokenResp that says accept-incomplete. The second brings the
 * AUTHENTICATE_MESSAGE: its NTLMv2 response is checked against the account's NT hash, its MIC when it has one, and the
 * exported session key comes out; the answer says accept-completed and, when the client sent a mechListMIC, carries
 * the server's (MS-SPNG 3.2.5.1), as Windows clients want. Anonymous and guest logons are refused.
 */

#ifndef DOS64_SERVER_AUTH_H
#define DOS64_SERVER_AUTH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AUTH_TOKEN_MAX 1024  ///< Room for any token the server writes.

/** Finds account @p user, its case aside: true with its NT hash. */
typedef bool (*auth_lookup)(void *context, const char *user, uint8_t hash[16]);

/** One logon, from NEGOTIATE to AUTHENTICATE. */
typedef struct
{
    bool     spnego;  ///< The client wrapped its messages in SPNEGO: the answers are wrapped too.
    uint32_t flags;   ///< The flags agreed in CHALLENGE.
    uint8_t  server_challenge[8];
    uint8_t  negotiate[256];  ///< The messages, for the MIC.
    size_t   negotiate_length;
    uint8_t  challenge[512];
    size_t   challenge_length;
    uint8_t  mech_types[64];  ///< NegTokenInit's mechTypes, DER, for the mechListMIC.
    size_t   mech_types_length;
    char     user[128];  ///< Who logged on, once done.
    char     domain[128];
    uint8_t  session_key[16];  ///< The exported session key, once done.
} auth_state;

/** The NEGOTIATE response's security buffer: a NegTokenInit offering NTLMSSP. Its length, or 0 when it does not fit. */
size_t auth_hint(uint8_t *out, size_t size);

/**
 * Reads the first SESSION_SETUP's token, @p length bytes at @p in, and writes the answer to @p out: the
 * CHALLENGE_MESSAGE with @p random as its challenge, naming the server @p server in domain @p domain, with time
 * @p filetime. Its length, or 0 when the token is not an NTLM negotiation.
 */
size_t auth_challenge(auth_state *state, const uint8_t *in, size_t length, const uint8_t random[8], const char *server,
                      const char *domain, uint64_t filetime, uint8_t *out, size_t size);

/**
 * Reads the second SESSION_SETUP's token and checks the logon against the account @p lookup finds: 1 with the answer
 * in @p out, its length in *@p written, and the user and session key in @p state; 0 when the logon is refused; -1
 * when the token is not an AUTHENTICATE_MESSAGE.
 */
int auth_authenticate(auth_state *state, const uint8_t *in, size_t length, auth_lookup lookup, void *context,
                      uint8_t *out, size_t size, size_t *written);

#endif  // DOS64_SERVER_AUTH_H