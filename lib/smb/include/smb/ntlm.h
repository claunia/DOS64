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
 * @file ntlm.h
 * @brief NTLMv2 authentication (MS-NLMP) in SPNEGO tokens (RFC 4178), as SMB2's session setup carries it.
 */

#ifndef DOS64_SMB_NTLM_H
#define DOS64_SMB_NTLM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SMB_NTLM_MESSAGE 1024  ///< Room for any of the three messages.

/// NegotiateFlags (MS-NLMP 2.2.2.5).
#define NTLMSSP_NEGOTIATE_UNICODE                  0x00000001u
#define NTLMSSP_REQUEST_TARGET                     0x00000004u
#define NTLMSSP_NEGOTIATE_SIGN                     0x00000010u
#define NTLMSSP_NEGOTIATE_NTLM                     0x00000200u
#define NTLMSSP_NEGOTIATE_ALWAYS_SIGN              0x00008000u
#define NTLMSSP_NEGOTIATE_EXTENDED_SESSIONSECURITY 0x00080000u
#define NTLMSSP_NEGOTIATE_TARGET_INFO              0x00800000u
#define NTLMSSP_NEGOTIATE_VERSION                  0x02000000u
#define NTLMSSP_NEGOTIATE_128                      0x20000000u
#define NTLMSSP_NEGOTIATE_KEY_EXCH                 0x40000000u
#define NTLMSSP_NEGOTIATE_56                       0x80000000u

    /** One authentication, from NEGOTIATE to AUTHENTICATE. */
    typedef struct
    {
        uint8_t  negotiate[64];
        size_t   negotiate_length;
        uint8_t  challenge[SMB_NTLM_MESSAGE];
        size_t   challenge_length;
        uint32_t flags;
        uint8_t  server_challenge[8];
        uint8_t  session_key[16];  ///< The exported session key, once authenticated.
    } smb_ntlm;

    /// UTF-16LE, as NTLM and SMB2 write names.

    /** Writes UTF-8 @p text as UTF-16LE into @p out, @p size bytes: the bytes written, or 0 when it does not fit. */
    size_t smb_utf16(const char *text, uint8_t *out, size_t size);

    /** Reads @p length bytes of UTF-16LE into UTF-8 in @p out, @p size bytes with the terminator: false if too long. */
    bool smb_utf8(const uint8_t *in, size_t length, char *out, size_t size);

    /// NTLMv2's computations (MS-NLMP 3.3.2), for the tests.

    /** NTOWFv2: HMAC-MD5 of the NT hash of @p password over the upper-cased user and the domain. */
    void smb_ntowfv2(const char *user, const char *domain, const char *password, uint8_t key[16]);

    /** The NT hash of @p password, MD4 of its UTF-16LE, which a server keeps in place of the password. */
    void smb_nt_hash(const char *password, uint8_t hash[16]);

    /** NTOWFv2 (MS-NLMP 3.3.2) from the NT hash @p hash rather than the password, as a server computes it. */
    void smb_ntowfv2_hash(const uint8_t hash[16], const char *user, const char *domain, uint8_t key[16]);

    /** The NTLMv2 response to @p server_challenge with @p blob (the "temp" of MS-NLMP), and the session base key. */
    void smb_ntlmv2_response(const uint8_t key[16], const uint8_t server_challenge[8], const uint8_t *blob,
                             size_t blob_length, uint8_t proof[16], uint8_t session_base_key[16]);

    /** LMv2's response, from the same key, with @p client_challenge after the proof: 24 bytes. */
    void smb_lmv2_response(const uint8_t key[16], const uint8_t server_challenge[8], const uint8_t client_challenge[8],
                           uint8_t response[24]);

    /// The messages.

    /** Starts: NEGOTIATE_MESSAGE, in @p ntlm->negotiate. */
    void smb_ntlm_negotiate(smb_ntlm *ntlm);

    /** Reads the server's CHALLENGE_MESSAGE: false when it is not one. */
    bool smb_ntlm_challenge(smb_ntlm *ntlm, const uint8_t *message, size_t length);

    /**
     * Writes AUTHENTICATE_MESSAGE into @p out: its length, or 0 when it does not fit. @p client_challenge and
     * @p timestamp (Windows' FILETIME, used when the server sends none) are the client's random and its time; the
     * MIC is computed, and the session key is left in @p ntlm. An empty @p user is an anonymous logon.
     */
    size_t smb_ntlm_authenticate(smb_ntlm *ntlm, const char *user, const char *domain, const char *password,
                                 const char *workstation, const uint8_t client_challenge[8], uint64_t timestamp,
                                 uint8_t *out, size_t size);

    /// SPNEGO.

    /** Wraps a NEGOTIATE_MESSAGE in GSS-API's NegTokenInit for NTLMSSP: its length, or 0 when it does not fit. */
    size_t smb_spnego_init(const uint8_t *token, size_t length, uint8_t *out, size_t size);

    /** Wraps an AUTHENTICATE_MESSAGE in a NegTokenResp: its length, or 0. */
    size_t smb_spnego_response(const uint8_t *token, size_t length, uint8_t *out, size_t size);

    /**
     * Finds the mechanism's token in a server's NegTokenResp: false when there is none. @p state gets negState: 0
     * accept-completed, 1 accept-incomplete, 2 reject, or -1 when it is not there.
     */
    bool smb_spnego_token(const uint8_t *message, size_t length, const uint8_t **token, size_t *token_length,
                          int *state);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SMB_NTLM_H