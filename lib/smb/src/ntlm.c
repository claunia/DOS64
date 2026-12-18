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
 * @file ntlm.c
 * @brief NTLMv2 authentication (MS-NLMP) in SPNEGO tokens (RFC 4178), as SMB2's session setup carries it.
 *
 * Written from Microsoft's MS-NLMP and RFC 4178. The client asks for NTLMv2 with extended session security and
 * 128-bit keys, without key exchange, signing or sealing: the session key is NTLMv2's session base key. The
 * AUTHENTICATE_MESSAGE carries a MIC, and tells the server so in its target information's MsvAvFlags.
 */

#include <base/string.h>
#include <smb/crypto.h>
#include <smb/ntlm.h>

#define AV_EOL       0
#define AV_FLAGS     6
#define AV_TIMESTAMP 7
#define AV_FLAG_MIC  0x00000002u
#define ANONYMOUS    0x00000800u

#define FIXED_AUTHENTICATE 88  ///< Through the MIC, where the payload starts.
#define MIC_OFFSET         72

static const uint8_t signature[8] = {'N', 'T', 'L', 'M', 'S', 'S', 'P', 0};

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) | (uint32_t)get16(p + 2) << 16; }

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

size_t smb_utf16(const char *text, uint8_t *out, size_t size)
{
    const uint8_t *s = (const uint8_t *)text;
    size_t         n = 0;

    while(*s)
    {
        uint32_t c    = *s++;
        int      more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;

        if(more) c &= 0x3F >> more;

        for(; more && (*s & 0xC0) == 0x80; more--) c = c << 6 | (*s++ & 0x3F);

        if(c >= 0x10000)
        {
            if(n + 4 > size) return 0;

            c -= 0x10000;
            put16(out + n, (uint16_t)(0xD800 | c >> 10));
            put16(out + n + 2, (uint16_t)(0xDC00 | (c & 0x3FF)));
            n += 4;
        }
        else
        {
            if(n + 2 > size) return 0;

            put16(out + n, (uint16_t)c);
            n += 2;
        }
    }

    return n;
}

bool smb_utf8(const uint8_t *in, size_t length, char *out, size_t size)
{
    size_t n = 0;

    for(size_t i = 0; i + 2 <= length; i += 2)
    {
        uint32_t c = get16(in + i);

        if(c >= 0xD800 && c < 0xDC00 && i + 4 <= length && get16(in + i + 2) >= 0xDC00 && get16(in + i + 2) < 0xE000)
        {
            c = 0x10000 + ((c - 0xD800) << 10) + (get16(in + i + 2) - 0xDC00);
            i += 2;
        }

        uint8_t bytes[4];
        size_t  count;

        if(c < 0x80)
        {
            bytes[0] = (uint8_t)c;
            count    = 1;
        }
        else if(c < 0x800)
        {
            bytes[0] = (uint8_t)(0xC0 | c >> 6);
            bytes[1] = (uint8_t)(0x80 | (c & 0x3F));
            count    = 2;
        }
        else if(c < 0x10000)
        {
            bytes[0] = (uint8_t)(0xE0 | c >> 12);
            bytes[1] = (uint8_t)(0x80 | (c >> 6 & 0x3F));
            bytes[2] = (uint8_t)(0x80 | (c & 0x3F));
            count    = 3;
        }
        else
        {
            bytes[0] = (uint8_t)(0xF0 | c >> 18);
            bytes[1] = (uint8_t)(0x80 | (c >> 12 & 0x3F));
            bytes[2] = (uint8_t)(0x80 | (c >> 6 & 0x3F));
            bytes[3] = (uint8_t)(0x80 | (c & 0x3F));
            count    = 4;
        }

        if(n + count + 1 > size) return false;

        base_memcpy(out + n, bytes, count);
        n += count;
    }

    if(n + 1 > size) return false;

    out[n] = '\0';
    return true;
}

void smb_nt_hash(const char *password, uint8_t hash[16])
{
    uint8_t buffer[512];
    size_t  n = smb_utf16(password, buffer, sizeof(buffer));

    smb_md4(buffer, n, hash);
    base_memset(buffer, 0, sizeof(buffer));
}

void smb_ntowfv2_hash(const uint8_t hash[16], const char *user, const char *domain, uint8_t key[16])
{
    uint8_t buffer[512];
    char    upper[256];

    base_strlcpy(upper, user, sizeof(upper));

    for(char *c = upper; *c; c++) *c = (char)base_toupper(*c);

    size_t n = smb_utf16(upper, buffer, sizeof(buffer));

    n += smb_utf16(domain, buffer + n, sizeof(buffer) - n);
    smb_hmac_md5(hash, 16, buffer, n, key);
}

void smb_ntowfv2(const char *user, const char *domain, const char *password, uint8_t key[16])
{
    uint8_t hash[16];

    smb_nt_hash(password, hash);
    smb_ntowfv2_hash(hash, user, domain, key);
}

void smb_ntlmv2_response(const uint8_t key[16], const uint8_t server_challenge[8], const uint8_t *blob,
                         size_t blob_length, uint8_t proof[16], uint8_t session_base_key[16])
{
    smb_hmac_md5_state hmac;

    smb_hmac_md5_init(&hmac, key, 16);
    smb_hmac_md5_update(&hmac, server_challenge, 8);
    smb_hmac_md5_update(&hmac, blob, blob_length);
    smb_hmac_md5_final(&hmac, proof);
    smb_hmac_md5(key, 16, proof, 16, session_base_key);
}

void smb_lmv2_response(const uint8_t key[16], const uint8_t server_challenge[8], const uint8_t client_challenge[8],
                       uint8_t response[24])
{
    uint8_t data[16];

    base_memcpy(data, server_challenge, 8);
    base_memcpy(data + 8, client_challenge, 8);
    smb_hmac_md5(key, 16, data, sizeof(data), response);
    base_memcpy(response + 16, client_challenge, 8);
}

void smb_ntlm_negotiate(smb_ntlm *ntlm)
{
    uint8_t *m = ntlm->negotiate;

    base_memset(ntlm, 0, sizeof(*ntlm));
    base_memcpy(m, signature, 8);
    put32(m + 8, 1);
    put32(m + 12, NTLMSSP_NEGOTIATE_UNICODE | NTLMSSP_REQUEST_TARGET | NTLMSSP_NEGOTIATE_NTLM |
                      NTLMSSP_NEGOTIATE_ALWAYS_SIGN | NTLMSSP_NEGOTIATE_EXTENDED_SESSIONSECURITY |
                      NTLMSSP_NEGOTIATE_128 | NTLMSSP_NEGOTIATE_56);
    // No domain or workstation: their fields are zero.
    ntlm->negotiate_length = 32;
}

bool smb_ntlm_challenge(smb_ntlm *ntlm, const uint8_t *m, size_t length)
{
    if(length < 48 || length > sizeof(ntlm->challenge) || base_memcmp(m, signature, 8) || get32(m + 8) != 2)
        return false;

    base_memcpy(ntlm->challenge, m, length);
    ntlm->challenge_length = length;
    ntlm->flags            = get32(m + 20);
    base_memcpy(ntlm->server_challenge, m + 24, 8);
    return true;
}

/** The server's target information, made ours: MsvAvFlags says a MIC follows. Its length; the timestamp's found. */
static size_t target_info(const smb_ntlm *ntlm, uint8_t *out, size_t size, const uint8_t **timestamp)
{
    const uint8_t *m      = ntlm->challenge;
    uint16_t       length = get16(m + 40);
    uint32_t       offset = get32(m + 44);
    size_t         n      = 0;
    bool           flags  = false;

    *timestamp = NULL;

    if(!(ntlm->flags & NTLMSSP_NEGOTIATE_TARGET_INFO) || offset + length > ntlm->challenge_length) length = 0;

    for(size_t at = 0; at + 4 <= length;)
    {
        uint16_t id = get16(m + offset + at), size_of = get16(m + offset + at + 2);

        if(id == AV_EOL || at + 4 + size_of > length) break;

        if(n + 4 + size_of + 12 > size) return 0;

        base_memcpy(out + n, m + offset + at, 4 + (size_t)size_of);

        if(id == AV_TIMESTAMP && size_of == 8) *timestamp = m + offset + at + 4;

        if(id == AV_FLAGS && size_of == 4)
        {
            put32(out + n + 4, get32(out + n + 4) | AV_FLAG_MIC);
            flags = true;
        }

        n += 4 + (size_t)size_of;
        at += 4 + (size_t)size_of;
    }

    if(!flags)
    {
        put16(out + n, AV_FLAGS);
        put16(out + n + 2, 4);
        put32(out + n + 4, AV_FLAG_MIC);
        n += 8;
    }

    put32(out + n, 0);  // MsvAvEOL.
    return n + 4;
}

/** Writes a security buffer's fields at @p field for @p length bytes of @p data appended at @p *at. */
static void payload(uint8_t *message, size_t field, size_t *at, const void *data, size_t length)
{
    put16(message + field, (uint16_t)length);
    put16(message + field + 2, (uint16_t)length);
    put32(message + field + 4, (uint32_t)*at);
    base_memcpy(message + *at, data, length);
    *at += length;
}

size_t smb_ntlm_authenticate(smb_ntlm *ntlm, const char *user, const char *domain, const char *password,
                             const char *workstation, const uint8_t client_challenge[8], uint64_t timestamp,
                             uint8_t *out, size_t size)
{
    uint8_t domain16[256], user16[256], host16[64], info[512], blob[600], key[16], proof[16], lm[24];
    size_t  domain_length = smb_utf16(domain, domain16, sizeof(domain16));
    size_t  user_length   = smb_utf16(user, user16, sizeof(user16));
    size_t  host_length   = smb_utf16(workstation, host16, sizeof(host16));
    bool    anonymous     = !user[0] && !password[0];

    if(size < FIXED_AUTHENTICATE + domain_length + user_length + host_length + sizeof(lm) + sizeof(blob) + 16) return 0;

    base_memset(out, 0, FIXED_AUTHENTICATE);
    base_memcpy(out, signature, 8);
    put32(out + 8, 3);

    uint32_t flags = ntlm->flags & (NTLMSSP_NEGOTIATE_UNICODE | NTLMSSP_NEGOTIATE_NTLM | NTLMSSP_NEGOTIATE_ALWAYS_SIGN |
                                    NTLMSSP_NEGOTIATE_EXTENDED_SESSIONSECURITY | NTLMSSP_NEGOTIATE_TARGET_INFO |
                                    NTLMSSP_NEGOTIATE_128 | NTLMSSP_NEGOTIATE_56);
    size_t   at    = FIXED_AUTHENTICATE;

    if(anonymous)
    {
        // An anonymous logon: no NT response, a single zero LM byte, and no session key (MS-NLMP 3.2.5.1.2).
        uint8_t zero = 0;

        put32(out + 60, flags | ANONYMOUS);
        payload(out, 28, &at, domain16, domain_length);
        payload(out, 36, &at, user16, 0);
        payload(out, 44, &at, host16, host_length);
        payload(out, 12, &at, &zero, 1);
        payload(out, 20, &at, &zero, 0);
        payload(out, 52, &at, &zero, 0);
        base_memset(ntlm->session_key, 0, sizeof(ntlm->session_key));
        return at;
    }

    const uint8_t *server_time;
    size_t         info_length = target_info(ntlm, info, sizeof(info), &server_time);

    if(!info_length) return 0;

    // The blob: version 1, the time (the server's when it sent one), the client's challenge and the target info.
    base_memset(blob, 0, 28);
    blob[0] = 1;
    blob[1] = 1;

    if(server_time)
        base_memcpy(blob + 8, server_time, 8);
    else
        for(int i = 0; i < 8; i++) blob[8 + i] = (uint8_t)(timestamp >> (8 * i));

    base_memcpy(blob + 16, client_challenge, 8);
    base_memcpy(blob + 28, info, info_length);
    base_memset(blob + 28 + info_length, 0, 4);

    size_t blob_length = 28 + info_length + 4;

    smb_ntowfv2(user, domain, password, key);
    smb_ntlmv2_response(key, ntlm->server_challenge, blob, blob_length, proof, ntlm->session_key);

    // With the server's timestamp the LM response is zeros (MS-NLMP 3.1.5.1.2).
    if(server_time)
        base_memset(lm, 0, sizeof(lm));
    else
        smb_lmv2_response(key, ntlm->server_challenge, client_challenge, lm);

    put32(out + 60, flags);
    payload(out, 28, &at, domain16, domain_length);
    payload(out, 36, &at, user16, user_length);
    payload(out, 44, &at, host16, host_length);
    payload(out, 12, &at, lm, sizeof(lm));

    size_t nt = at;

    base_memcpy(out + at, proof, 16);
    base_memcpy(out + at + 16, blob, blob_length);
    at += 16 + blob_length;
    put16(out + 20, (uint16_t)(at - nt));
    put16(out + 22, (uint16_t)(at - nt));
    put32(out + 24, (uint32_t)nt);
    payload(out, 52, &at, lm, 0);

    // The MIC: HMAC-MD5 under the session key of the three messages, the MIC's place zeroed (MS-NLMP 3.1.5.1.2).
    smb_hmac_md5_state hmac;
    uint8_t            mic[16];

    smb_hmac_md5_init(&hmac, ntlm->session_key, 16);
    smb_hmac_md5_update(&hmac, ntlm->negotiate, ntlm->negotiate_length);
    smb_hmac_md5_update(&hmac, ntlm->challenge, ntlm->challenge_length);
    smb_hmac_md5_update(&hmac, out, at);
    smb_hmac_md5_final(&hmac, mic);
    base_memcpy(out + MIC_OFFSET, mic, 16);
    return at;
}

/// SPNEGO's DER.

static const uint8_t spnego_oid[]  = {0x06, 0x06, 0x2B, 0x06, 0x01, 0x05, 0x05, 0x02};
static const uint8_t ntlmssp_oid[] = {0x06, 0x0A, 0x2B, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x02, 0x02, 0x0A};

static size_t der_size(size_t length) { return length < 0x80 ? 1 : length < 0x100 ? 2 : 3; }

/** Writes a tag and @p length at @p out: the bytes written. */
static size_t der_header(uint8_t *out, uint8_t tag, size_t length)
{
    out[0] = tag;

    if(length < 0x80)
    {
        out[1] = (uint8_t)length;
        return 2;
    }

    if(length < 0x100)
    {
        out[1] = 0x81;
        out[2] = (uint8_t)length;
        return 3;
    }

    out[1] = 0x82;
    out[2] = (uint8_t)(length >> 8);
    out[3] = (uint8_t)length;
    return 4;
}

/** Wraps @p length bytes at @p body in tags from the inside out; @p tags lists them outermost first. */
static size_t der_wrap(uint8_t *out, size_t size, const uint8_t *tags, size_t count, const uint8_t *prefix,
                       size_t prefix_length, size_t prefix_level, const uint8_t *body, size_t length)
{
    size_t sizes[8];
    size_t inner = length;

    for(size_t i = count; i-- > 0;)
    {
        if(i == prefix_level) inner += prefix_length;

        sizes[i] = inner;
        inner += 1 + der_size(inner);
    }

    if(inner > size) return 0;

    size_t at = 0;

    for(size_t i = 0; i < count; i++)
    {
        at += der_header(out + at, tags[i], sizes[i]);

        if(i == prefix_level)
        {
            base_memcpy(out + at, prefix, prefix_length);
            at += prefix_length;
        }
    }

    base_memcpy(out + at, body, length);
    return at + length;
}

size_t smb_spnego_init(const uint8_t *token, size_t length, uint8_t *out, size_t size)
{
    // [APPLICATION 0] { SPNEGO's OID, [0] NegTokenInit { [0] mechTypes { NTLMSSP }, [2] mechToken } }.
    uint8_t mech[32];
    size_t  m = 0;

    m += der_header(mech + m, 0xA0, 2 + sizeof(ntlmssp_oid));
    m += der_header(mech + m, 0x30, sizeof(ntlmssp_oid));
    base_memcpy(mech + m, ntlmssp_oid, sizeof(ntlmssp_oid));
    m += sizeof(ntlmssp_oid);

    // The mechanism list goes before the token, inside the sequence; the OID of SPNEGO inside the application tag.
    uint8_t inner[SMB_NTLM_MESSAGE + 64];
    size_t  n = der_wrap(inner, sizeof(inner), (const uint8_t[]){0xA2, 0x04}, 2, NULL, 0, 99, token, length);

    if(!n) return 0;

    uint8_t sequence[SMB_NTLM_MESSAGE + 128];
    size_t  s = der_wrap(sequence, sizeof(sequence), (const uint8_t[]){0xA0, 0x30}, 2, mech, m, 1, inner, n);

    if(!s) return 0;

    return der_wrap(out, size, (const uint8_t[]){0x60}, 1, spnego_oid, sizeof(spnego_oid), 0, sequence, s);
}

size_t smb_spnego_response(const uint8_t *token, size_t length, uint8_t *out, size_t size)
{
    // [1] NegTokenResp { [2] responseToken }.
    return der_wrap(out, size, (const uint8_t[]){0xA1, 0x30, 0xA2, 0x04}, 4, NULL, 0, 99, token, length);
}

/** Reads a TLV at @p *p: false when it runs past @p end. */
static bool der_read(const uint8_t **p, const uint8_t *end, uint8_t *tag, const uint8_t **value, size_t *length)
{
    const uint8_t *q = *p;

    if(end - q < 2) return false;

    *tag       = *q++;
    size_t len = *q++;

    if(len & 0x80)
    {
        size_t bytes = len & 0x7F;

        if(bytes == 0 || bytes > 3 || (size_t)(end - q) < bytes) return false;

        for(len = 0; bytes--;) len = len << 8 | *q++;
    }

    if((size_t)(end - q) < len) return false;

    *value  = q;
    *length = len;
    *p      = q + len;
    return true;
}

bool smb_spnego_token(const uint8_t *message, size_t length, const uint8_t **token, size_t *token_length, int *state)
{
    const uint8_t *p = message, *end = message + length, *value, *seq;
    size_t         size, seq_length;
    uint8_t        tag;

    *state = -1;
    *token = NULL;

    if(!der_read(&p, end, &tag, &value, &size) || tag != 0xA1) return false;

    p = value;

    if(!der_read(&p, value + size, &tag, &seq, &seq_length) || tag != 0x30) return false;

    for(p = seq; p < seq + seq_length;)
    {
        const uint8_t *field, *inner;
        size_t         field_length, inner_length;
        uint8_t        inner_tag;

        if(!der_read(&p, seq + seq_length, &tag, &field, &field_length)) return false;

        const uint8_t *q = field;

        if(!der_read(&q, field + field_length, &inner_tag, &inner, &inner_length)) return false;

        if(tag == 0xA0 && inner_tag == 0x0A && inner_length == 1)
            *state = inner[0];
        else if(tag == 0xA2 && inner_tag == 0x04)
        {
            *token        = inner;
            *token_length = inner_length;
        }
    }

    return *token != NULL;
}