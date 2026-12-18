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
 * @file auth.c
 * @brief SERVER.EXE's logons: NTLMv2 in SPNEGO, the server's side.
 */

#include "auth.h"

#include <smb/crypto.h>
#include <smb/ntlm.h>
#include <string.h>

#define NTLM_CHALLENGE    2
#define NTLM_AUTHENTICATE 3
#define AUTHENTICATE_MIC  72  ///< Where AUTHENTICATE_MESSAGE's MIC is.
#define BLOB_MIN          28  ///< An NTLMv2 blob's fixed part, before its AV pairs.

#define TARGET_TYPE_DOMAIN 0x00010000u
#define NEGOTIATE_SEAL     0x00000020u

#define AV_EOL          0
#define AV_NB_COMPUTER  1
#define AV_NB_DOMAIN    2
#define AV_DNS_COMPUTER 3
#define AV_DNS_DOMAIN   4
#define AV_FLAGS        6
#define AV_TIMESTAMP    7
#define AV_FLAG_MIC     0x00000002u

static const uint8_t spnego_oid[]  = {0x06, 0x06, 0x2B, 0x06, 0x01, 0x05, 0x05, 0x02};
static const uint8_t ntlmssp_oid[] = {0x06, 0x0A, 0x2B, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x02, 0x02, 0x0A};
static const uint8_t signature[8]  = {'N', 'T', 'L', 'M', 'S', 'S', 'P', 0};

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
}

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }

/// DER, as SPNEGO's tokens are written.

/** Reads the element at *@p p: its tag, value and length, *@p p moved past it. False when it runs past @p end. */
static bool der_read(const uint8_t **p, const uint8_t *end, uint8_t *tag, const uint8_t **value, size_t *length)
{
    const uint8_t *at = *p;

    if(end - at < 2) return false;

    *tag         = *at++;
    size_t count = *at++;

    if(count & 0x80)
    {
        size_t bytes = count & 0x7F;

        if(!bytes || bytes > 3 || (size_t)(end - at) < bytes) return false;

        for(count = 0; bytes--;) count = count << 8 | *at++;
    }

    if((size_t)(end - at) < count) return false;

    *value  = at;
    *length = count;
    *p      = at + count;
    return true;
}

/** Writes an element of @p tag around @p length bytes at @p value to @p out: its size, or 0 when it does not fit. */
static size_t der(uint8_t *out, size_t size, uint8_t tag, const uint8_t *value, size_t length)
{
    uint8_t header[4] = {tag};
    size_t  n         = 2;

    if(length < 0x80)
        header[1] = (uint8_t)length;
    else if(length < 0x100)
    {
        header[1] = 0x81;
        header[2] = (uint8_t)length;
        n         = 3;
    }
    else
    {
        header[1] = 0x82;
        header[2] = (uint8_t)(length >> 8);
        header[3] = (uint8_t)length;
        n         = 4;
    }

    if(n + length > size) return 0;

    memmove(out + n, value, length);
    memcpy(out, header, n);
    return n + length;
}

size_t auth_hint(uint8_t *out, size_t size)
{
    // [APPLICATION 0] { SPNEGO, [0] NegTokenInit { [0] mechTypes { NTLMSSP } } }.
    uint8_t a[64], b[64];
    size_t  n = der(a, sizeof(a), 0x30, ntlmssp_oid, sizeof(ntlmssp_oid));

    n = der(b, sizeof(b), 0xA0, a, n);
    n = der(a, sizeof(a), 0x30, b, n);
    n = der(b + sizeof(spnego_oid), sizeof(b) - sizeof(spnego_oid), 0xA0, a, n);
    memcpy(b, spnego_oid, sizeof(spnego_oid));
    return n ? der(out, size, 0x60, b, sizeof(spnego_oid) + n) : 0;
}

/** Writes a NegTokenResp: negState @p state, the mechanism when @p mech, a token and a mechListMIC when given. */
static size_t neg_token_resp(uint8_t *out, size_t size, int state, bool mech, const uint8_t *token, size_t length,
                             const uint8_t *mic, size_t mic_length)
{
    uint8_t inner[AUTH_TOKEN_MAX], part[AUTH_TOKEN_MAX], octets[AUTH_TOKEN_MAX];
    size_t  n             = 0, m;
    uint8_t enumerated[3] = {0x0A, 0x01, (uint8_t)state};

    n += der(inner + n, sizeof(inner) - n, 0xA0, enumerated, sizeof(enumerated));

    if(mech) n += der(inner + n, sizeof(inner) - n, 0xA1, ntlmssp_oid, sizeof(ntlmssp_oid));

    if(token)
    {
        if(!(m = der(octets, sizeof(octets), 0x04, token, length))) return 0;

        n += der(inner + n, sizeof(inner) - n, 0xA2, octets, m);
    }

    if(mic)
    {
        m = der(octets, sizeof(octets), 0x04, mic, mic_length);
        n += der(inner + n, sizeof(inner) - n, 0xA3, octets, m);
    }

    if(!(m = der(part, sizeof(part), 0x30, inner, n))) return 0;

    return der(out, size, 0xA1, part, m);
}

/**
 * Finds the NTLM message in a client's token: in a NegTokenInit (keeping its mechTypes), in a NegTokenResp (with its
 * mechListMIC, if any), or bare. False when there is none.
 */
static bool ntlm_of(auth_state *state, const uint8_t *in, size_t length, const uint8_t **message,
                    size_t *message_length, const uint8_t **mic, size_t *mic_length)
{
    const uint8_t *p = in, *end = in + length, *value, *list;
    size_t         size;
    uint8_t        tag;

    *mic = NULL;

    if(length >= 8 && !memcmp(in, signature, 8))
    {
        *message        = in;
        *message_length = length;
        return true;
    }

    state->spnego = true;

    if(!der_read(&p, end, &tag, &value, &size)) return false;

    if(tag == 0x60)
    {
        // The OID, then [0] NegTokenInit.
        p   = value;
        end = value + size;

        if(!der_read(&p, end, &tag, &value, &size) || tag != 0x06) return false;

        if(!der_read(&p, end, &tag, &value, &size) || tag != 0xA0) return false;
    }
    else if(tag != 0xA1)
        return false;

    p   = value;
    end = value + size;

    if(!der_read(&p, end, &tag, &list, &size) || tag != 0x30) return false;

    *message = NULL;

    for(p = list, end = list + size; p < end;)
    {
        const uint8_t *element = p, *inner;
        size_t         inner_length;

        if(!der_read(&p, end, &tag, &value, &size)) return false;

        // [0] in a NegTokenInit is mechTypes, kept whole for the mechListMIC.
        if(tag == 0xA0 && element[0] == 0xA0 && size <= sizeof(state->mech_types) && *in == 0x60)
        {
            memcpy(state->mech_types, value, size);
            state->mech_types_length = size;
            continue;
        }

        if((tag == 0xA2 || tag == 0xA3) && der_read(&value, value + size, &tag, &inner, &inner_length) && tag == 0x04)
        {
            if(element[0] == 0xA2)
            {
                *message        = inner;
                *message_length = inner_length;
            }
            else if(*in == 0xA1)
            {
                *mic        = inner;
                *mic_length = inner_length;
            }
        }
    }

    return *message && *message_length >= 12 && !memcmp(*message, signature, 8);
}

/** Appends an AV pair with UTF-8 @p text as UTF-16LE. */
static size_t av_text(uint8_t *out, size_t size, uint16_t id, const char *text)
{
    if(size < 4) return 0;

    size_t n = smb_utf16(text, out + 4, size - 4);

    put16(out, id);
    put16(out + 2, (uint16_t)n);
    return n + 4;
}

size_t auth_challenge(auth_state *state, const uint8_t *in, size_t length, const uint8_t random[8], const char *server,
                      const char *domain, uint64_t filetime, uint8_t *out, size_t size)
{
    const uint8_t *message, *mic;
    size_t         message_length, mic_length;

    memset(state, 0, sizeof(*state));

    if(!ntlm_of(state, in, length, &message, &message_length, &mic, &mic_length) || get32(message + 8) != 1 ||
       message_length > sizeof(state->negotiate))
        return 0;

    uint32_t asked = get32(message + 12);

    // Only Unicode: every client since Windows NT speaks it.
    if(!(asked & NTLMSSP_NEGOTIATE_UNICODE)) return 0;

    memcpy(state->negotiate, message, message_length);
    state->negotiate_length = message_length;
    memcpy(state->server_challenge, random, 8);
    state->flags = NTLMSSP_NEGOTIATE_UNICODE | NTLMSSP_REQUEST_TARGET | NTLMSSP_NEGOTIATE_NTLM |
                   NTLMSSP_NEGOTIATE_ALWAYS_SIGN | TARGET_TYPE_DOMAIN | NTLMSSP_NEGOTIATE_EXTENDED_SESSIONSECURITY |
                   NTLMSSP_NEGOTIATE_TARGET_INFO | NTLMSSP_NEGOTIATE_VERSION |
                   (asked & (NTLMSSP_NEGOTIATE_SIGN | NEGOTIATE_SEAL | NTLMSSP_NEGOTIATE_KEY_EXCH |
                             NTLMSSP_NEGOTIATE_128 | NTLMSSP_NEGOTIATE_56));

    uint8_t *c  = state->challenge;
    size_t   at = 56, n;

    memset(c, 0, 56);
    memcpy(c, signature, 8);
    put32(c + 8, NTLM_CHALLENGE);
    put32(c + 20, state->flags);
    memcpy(c + 24, random, 8);

    // Windows 7's version, and NTLMSSP_REVISION_W2K3.
    static const uint8_t version[8] = {6, 1, 0xB1, 0x1D, 0, 0, 0, 15};

    memcpy(c + 48, version, 8);

    // The target's name, then its information.
    n = smb_utf16(domain, c + at, sizeof(state->challenge) - at);
    put16(c + 12, (uint16_t)n);
    put16(c + 14, (uint16_t)n);
    put32(c + 16, (uint32_t)at);
    at += n;

    size_t info = at;

    at += av_text(c + at, sizeof(state->challenge) - at, AV_NB_DOMAIN, domain);
    at += av_text(c + at, sizeof(state->challenge) - at, AV_NB_COMPUTER, server);
    at += av_text(c + at, sizeof(state->challenge) - at, AV_DNS_DOMAIN, domain);
    at += av_text(c + at, sizeof(state->challenge) - at, AV_DNS_COMPUTER, server);

    if(at + 16 > sizeof(state->challenge)) return 0;

    put16(c + at, AV_TIMESTAMP);
    put16(c + at + 2, 8);
    put32(c + at + 4, (uint32_t)filetime);
    put32(c + at + 8, (uint32_t)(filetime >> 32));
    put32(c + at + 12, AV_EOL);
    at += 16;
    put16(c + 40, (uint16_t)(at - info));
    put16(c + 42, (uint16_t)(at - info));
    put32(c + 44, (uint32_t)info);
    state->challenge_length = at;

    if(!state->spnego)
    {
        if(at > size) return 0;

        memcpy(out, c, at);
        return at;
    }

    return neg_token_resp(out, size, 1, true, c, at, NULL, 0);
}

/** A field of an AUTHENTICATE_MESSAGE at @p offset: false when it is outside the message. */
static bool field(const uint8_t *message, size_t length, size_t offset, const uint8_t **value, size_t *size)
{
    *size         = get16(message + offset);
    uint32_t from = get32(message + offset + 4);

    if(from > length || *size > length - from) return false;

    *value = message + from;
    return true;
}

/** Whether the NTLMv2 blob's AV pairs say that the message has a MIC. */
static bool has_mic(const uint8_t *blob, size_t length)
{
    for(size_t at = BLOB_MIN; at + 4 <= length;)
    {
        uint16_t id = get16(blob + at), size = get16(blob + at + 2);

        if(id == AV_EOL || at + 4 + size > length) break;

        if(id == AV_FLAGS && size >= 4) return (get32(blob + at + 4) & AV_FLAG_MIC) != 0;

        at += 4 + (size_t)size;
    }

    return false;
}

/** The server's mechListMIC: NTLMSSP's signature, sequence 0, of the client's mechTypes (MS-NLMP 3.4.4.2). */
static void server_mic(const auth_state *state, uint8_t mic[16])
{
    static const char sign[] = "session key to server-to-client signing key magic constant";
    static const char seal[] = "session key to server-to-client sealing key magic constant";
    uint8_t           key[16 + sizeof(seal)], signing[16], sealing[16], data[4 + 64], checksum[16];

    memcpy(key, state->session_key, 16);
    memcpy(key + 16, sign, sizeof(sign));
    smb_md5(key, 16 + sizeof(sign), signing);
    memcpy(key + 16, seal, sizeof(seal));
    smb_md5(key, 16 + sizeof(seal), sealing);

    memset(data, 0, 4);
    memcpy(data + 4, state->mech_types, state->mech_types_length);
    smb_hmac_md5(signing, 16, data, 4 + state->mech_types_length, checksum);

    if(state->flags & NTLMSSP_NEGOTIATE_KEY_EXCH) smb_rc4(sealing, 16, checksum, 8);

    put32(mic, 1);
    memcpy(mic + 4, checksum, 8);
    put32(mic + 12, 0);
}

int auth_authenticate(auth_state *state, const uint8_t *in, size_t length, auth_lookup lookup, void *context,
                      uint8_t *out, size_t size, size_t *written)
{
    const uint8_t *m, *mic, *nt, *user, *domain, *key;
    size_t         m_length, mic_length, nt_length, user_length, domain_length, key_length;
    uint8_t        hash[16], response_key[16], proof[16], base_key[16];

    if(!ntlm_of(state, in, length, &m, &m_length, &mic, &mic_length) || m_length < 64 ||
       get32(m + 8) != NTLM_AUTHENTICATE || !field(m, m_length, 20, &nt, &nt_length) ||
       !field(m, m_length, 28, &domain, &domain_length) || !field(m, m_length, 36, &user, &user_length) ||
       !field(m, m_length, 52, &key, &key_length))
        return -1;

    // NTLMv2 only: anonymous logons have no response, and NTLMv1's is 24 bytes.
    if(!smb_utf8(user, user_length, state->user, sizeof(state->user)) ||
       !smb_utf8(domain, domain_length, state->domain, sizeof(state->domain)) || !state->user[0] ||
       nt_length < 16 + BLOB_MIN || !lookup(context, state->user, hash))
        return 0;

    const uint8_t *blob        = nt + 16;
    size_t         blob_length = nt_length - 16;

    smb_ntowfv2_hash(hash, state->user, state->domain, response_key);
    smb_ntlmv2_response(response_key, state->server_challenge, blob, blob_length, proof, base_key);
    memset(hash, 0, sizeof(hash));

    if(memcmp(proof, nt, 16)) return 0;

    // The key exchange: the client's random session key, encrypted with the session base key.
    memcpy(state->session_key, base_key, 16);

    if((state->flags & NTLMSSP_NEGOTIATE_KEY_EXCH) && key_length == 16)
    {
        memcpy(state->session_key, key, 16);
        smb_rc4(base_key, 16, state->session_key, 16);
    }

    // The MIC covers the three messages, its own place zeroed.
    if(has_mic(blob, blob_length) && m_length >= AUTHENTICATE_MIC + 16)
    {
        uint8_t            copy[2048], expected[16];
        smb_hmac_md5_state hmac;

        if(m_length > sizeof(copy)) return 0;

        memcpy(copy, m, m_length);
        memset(copy + AUTHENTICATE_MIC, 0, 16);
        smb_hmac_md5_init(&hmac, state->session_key, 16);
        smb_hmac_md5_update(&hmac, state->negotiate, state->negotiate_length);
        smb_hmac_md5_update(&hmac, state->challenge, state->challenge_length);
        smb_hmac_md5_update(&hmac, copy, m_length);
        smb_hmac_md5_final(&hmac, expected);

        if(memcmp(expected, m + AUTHENTICATE_MIC, 16)) return 0;
    }

    if(!state->spnego)
    {
        *written = 0;
        return 1;
    }

    uint8_t own[16];

    if(mic && state->mech_types_length) server_mic(state, own);

    *written = neg_token_resp(out, size, 0, false, NULL, 0, mic && state->mech_types_length ? own : NULL, 16);
    return *written ? 1 : -1;
}