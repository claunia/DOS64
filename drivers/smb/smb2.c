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
 * @file smb2.c
 * @brief An SMB2 and SMB3 client (MS-SMB2): one connection to a server, its session and its trees, in blocking calls.
 *
 * Written from Microsoft's MS-SMB2. Dialects 2.0.2, 2.1, 3.0, 3.0.2 and 3.1.1 are offered. 3.1.1's NEGOTIATE carries
 * contexts for pre-authentication integrity (SHA-512) and encryption (AES-128-GCM, then AES-128-CCM), and a SHA-512
 * hash chained over the NEGOTIATE and the logon's messages is the context its keys are derived with. Messages are
 * signed when the server requires it, once the session is set up: with HMAC-SHA256 under NTLM's session key in 2.0.2
 * and 2.1, and with AES-128-CMAC under the key SP800-108 derives from it in 3.0 and 3.0.2; signed answers are checked.
 * In 3.0 and 3.0.2, a session or share the server wants encrypted has every message after it wrapped in a transform
 * header and encrypted with AES-128-CCM, under keys derived from the session key as the signing key is; encrypted
 * messages are not also signed. One request is outstanding at a time, with one credit: READ and WRITE move SMB_MAX_IO
 * bytes at most. Interim STATUS_PENDING responses are waited past.
 *
 * The first message is SMB1's NEGOTIATE, offering SMB2's wildcard and SMB1's NT LM 0.12: a server that speaks SMB2
 * answers with the wildcard, and SMB2's NEGOTIATE follows; one that speaks only SMB1 picks NT LM 0.12, and each
 * function then hands the connection to smb1.c.
 */

#include "smb2.h"
#include <base/string.h>
#include <smb/crypto.h>
#include <smb/ntlm.h>

#include "smb1.h"

#define HEADER  64
#define NETBIOS 4
#define BODY    (NETBIOS + HEADER)  ///< Where a request's body starts in the buffer.

#define NEGOTIATE       0x0000
#define SESSION_SETUP   0x0001
#define LOGOFF          0x0002
#define TREE_CONNECT    0x0003
#define TREE_DISCONNECT 0x0004
#define CREATE          0x0005
#define CLOSE           0x0006
#define FLUSH           0x0007
#define READ            0x0008
#define WRITE           0x0009
#define QUERY_DIRECTORY 0x000E
#define QUERY_INFO      0x0010
#define SET_INFO        0x0011
#define LOCK            0x000A

#define FLAG_RESPONSE 0x00000001u
#define FLAG_ASYNC    0x00000002u
#define FLAG_SIGNED   0x00000008u
#define SIGNATURE     48  ///< Where the signature is, in the header.
#define TRANSFORM     52  ///< A transform header's size: what an encrypted message adds.

#define CAP_ENCRYPTION       0x00000040u
#define SESSION_ENCRYPT_DATA 0x0004
#define SHARE_ENCRYPT_DATA   0x00008000u
#define TRANSFORM_ENCRYPTED  0x0001  ///< The transform header's flags: encrypted, with AES-128-CCM in 3.0.x.

#define CONTEXT_PREAUTH    0x0001
#define CONTEXT_ENCRYPTION 0x0002
#define PREAUTH_SHA512     0x0001
#define CIPHER_AES128_CCM  0x0001
#define CIPHER_AES128_GCM  0x0002

#define INFO_FILE       1
#define INFO_FILESYSTEM 2

#define FILE_BASIC          4
#define FILE_RENAME         10
#define FILE_DISPOSITION    13
#define FILE_END_OF_FILE    20
#define FILE_NETWORK_OPEN   34
#define FILE_BOTH_DIRECTORY 3
#define FS_VOLUME           1
#define FS_FULL_SIZE        7

#define STATUS_BUFFER_OVERFLOW 0x80000005u

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) | (uint32_t)get16(p + 2) << 16; }

static uint64_t get64(const uint8_t *p) { return (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32; }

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

static void put64(uint8_t *p, uint64_t v)
{
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
}

/** Starts a request: the header, and the body's place cleared for @p body bytes. */
static uint8_t *begin(smb_client *c, uint16_t command, uint32_t tree, size_t body)
{
    uint8_t *h = c->buffer + NETBIOS;

    base_memset(h, 0, HEADER + body);
    h[0] = 0xFE;
    h[1] = 'S';
    h[2] = 'M';
    h[3] = 'B';
    put16(h + 4, HEADER);
    put16(h + 6, c->dialect > 0x0202 ? 1 : 0);  // CreditCharge, reserved in 2.0.2.
    put16(h + 12, command);
    put16(h + 14, 32);  // Credits asked for: plenty.
    put64(h + 24, c->message_id);
    put32(h + 36, tree);
    put64(h + 40, c->session_id);
    return h + HEADER;
}

static smb_status failed(smb_client *c)
{
    c->connected = false;
    return SMB_STATUS_CONNECTION_FAILED;
}

/** The signature of the message of @p length bytes at @p h, whose own signature is taken as zeros. */
static void signature_of(const smb_client *c, uint8_t *h, size_t length, uint8_t out[16])
{
    uint8_t saved[16], digest[32];

    // @p out may be the signature's own place: it is written last.
    base_memcpy(saved, h + SIGNATURE, 16);
    base_memset(h + SIGNATURE, 0, 16);

    if(c->dialect >= 0x0300)
        smb_aes_cmac(c->signing_key, h, length, digest);
    else
        smb_hmac_sha256(c->ntlm_key, 16, h, length, digest);

    base_memcpy(h + SIGNATURE, saved, 16);
    base_memcpy(out, digest, 16);
}

/**
 * Sends the request of @p body bytes and waits for its response, in c->buffer from its SMB2 header: the status. The
 * response's body is at c->buffer + BODY, c->length - HEADER bytes.
 */
/**
 * Wraps the message of @p length bytes at c->buffer + NETBIOS in a transform header and encrypts it, under the key for
 * what the client sends: the wrapped message's length.
 */
static size_t encrypt(smb_client *c, size_t length)
{
    uint8_t *t = c->buffer + NETBIOS;

    base_memmove(t + TRANSFORM, t, length);
    base_memset(t, 0, TRANSFORM);
    t[0] = 0xFD;
    t[1] = 'S';
    t[2] = 'M';
    t[3] = 'B';

    // Each message's nonce is new: a counter, in the 11 bytes AES-CCM uses.
    put64(t + 20, ++c->nonce);
    put32(t + 36, (uint32_t)length);
    put16(t + 42, TRANSFORM_ENCRYPTED);
    put64(t + 44, c->session_id);

    // The header from the nonce on is authenticated with the message: by AES-GCM, with 12 bytes of nonce, when 3.1.1
    // chose it.
    if(c->cipher == CIPHER_AES128_GCM)
        smb_aes_gcm_encrypt(c->encryption_key, t + 20, t + 20, 32, t + TRANSFORM, length, t + 4);
    else
        smb_aes_ccm_encrypt(c->encryption_key, t + 20, t + 20, 32, t + TRANSFORM, length, t + 4);

    return TRANSFORM + length;
}

/** Unwraps the transform message of @p size bytes at c->buffer + NETBIOS in place: the message's size, or 0. */
static size_t decrypt(smb_client *c, size_t size)
{
    uint8_t *t = c->buffer + NETBIOS;

    if(!c->has_keys || size < TRANSFORM + HEADER) return 0;

    size_t length = get32(t + 36);

    if(length != size - TRANSFORM || get64(t + 44) != c->session_id) return 0;

    bool opened = c->cipher == CIPHER_AES128_GCM
                      ? smb_aes_gcm_decrypt(c->decryption_key, t + 20, t + 20, 32, t + TRANSFORM, length, t + 4)
                      : smb_aes_ccm_decrypt(c->decryption_key, t + 20, t + 20, 32, t + TRANSFORM, length, t + 4);

    if(!opened) return 0;

    base_memmove(t, t + TRANSFORM, length);
    return length;
}

static smb_status transact(smb_client *c, size_t body)
{
    const smb_transport *t      = c->transport;
    size_t               length = HEADER + body;
    uint64_t             id     = c->message_id++;

    if(!c->connected) return SMB_STATUS_CONNECTION_FAILED;

    c->buffer[0] = 0;
    c->buffer[1] = (uint8_t)(length >> 16);
    c->buffer[2] = (uint8_t)(length >> 8);
    c->buffer[3] = (uint8_t)length;

    // Signed once the session is set up: every request but those that set it up.
    uint8_t *request = c->buffer + NETBIOS;

    bool setup = get16(request + 12) == NEGOTIATE || get16(request + 12) == SESSION_SETUP;

    // 3.1.1 signs TREE_CONNECT in any session with a key, whether or not the server requires signing.
    bool sign = c->signing || (c->dialect == 0x0311 && c->keyed && get16(request + 12) == TREE_CONNECT);

    if(c->encrypting && !setup)
        length = encrypt(c, length);
    else if(sign && !setup)
    {
        put32(request + 16, get32(request + 16) | FLAG_SIGNED);
        signature_of(c, request, length, request + SIGNATURE);
    }

    c->buffer[1] = (uint8_t)(length >> 16);
    c->buffer[2] = (uint8_t)(length >> 8);
    c->buffer[3] = (uint8_t)length;

    if(!t->send(t->context, c->buffer, NETBIOS + length)) return failed(c);

    for(;;)
    {
        uint8_t nb[NETBIOS];

        if(!t->receive(t->context, nb, NETBIOS)) return failed(c);

        size_t size = (size_t)nb[1] << 16 | (size_t)nb[2] << 8 | nb[3];

        if(nb[0] != 0 || size < HEADER || size > sizeof(c->buffer) - NETBIOS) return failed(c);

        if(!t->receive(t->context, c->buffer + NETBIOS, size)) return failed(c);

        const uint8_t *h         = c->buffer + NETBIOS;
        bool           encrypted = h[0] == 0xFD && h[1] == 'S' && h[2] == 'M' && h[3] == 'B';

        // An encrypted answer, which only this session's keys open.
        if(encrypted && (size = decrypt(c, size)) < HEADER) return failed(c);

        if(h[0] != 0xFE || h[1] != 'S' || h[2] != 'M' || h[3] != 'B' || !(get32(h + 16) & FLAG_RESPONSE))
            return failed(c);

        // Notifications for other messages, such as oplock breaks, are not this one's answer.
        if(get64(h + 24) != id) continue;

        smb_status status = get32(h + 8);

        // The answer comes later: an interim response says so.
        if(status == SMB_STATUS_PENDING && get32(h + 16) & FLAG_ASYNC) continue;

        // A signed answer whose signature is not this session's is not the server's.
        if(c->signing && !encrypted && get32(h + 16) & FLAG_SIGNED)
        {
            uint8_t expected[16];

            signature_of(c, c->buffer + NETBIOS, size, expected);

            if(base_memcmp(expected, h + SIGNATURE, 16)) return failed(c);
        }

        c->length = size;
        return status;
    }
}

static const uint8_t *body_of(const smb_client *c) { return c->buffer + BODY; }

/** Whether the response's body holds @p offset + @p length bytes. */
static bool holds(const smb_client *c, size_t offset, size_t length)
{ return offset >= HEADER && offset + length <= c->length; }

/** Writes @p path as SMB2 wants it at @p out: UTF-16, '\' between names, no leading one. Its length, or 0. */
static size_t path16(const char *path, uint8_t *out, size_t size, bool *ok)
{
    char   copy[SMB_PATH_MAX];
    size_t n = 0;

    while(*path == '\\' || *path == '/') path++;

    for(; *path && n + 1 < sizeof(copy); path++) copy[n++] = *path == '/' ? '\\' : *path;

    copy[n] = '\0';

    // A trailing separator names the same directory.
    while(n && copy[n - 1] == '\\') copy[--n] = '\0';

    *ok = true;

    if(!n) return 0;

    size_t length = smb_utf16(copy, out, size);

    *ok = length != 0;
    return length;
}

smb_status smb_negotiate(smb_client *c, const smb_transport *transport)
{
    base_memset(c, 0, sizeof(*c));
    c->transport = transport;
    c->connected = true;
    transport->random(transport->context, c->client_guid, sizeof(c->client_guid));

    bool       smb2;
    smb_status first = smb1_negotiate(c, &smb2);

    if(first != SMB_STATUS_SUCCESS || !smb2) return first;

    static const uint16_t dialects[] = {0x0202, 0x0210, 0x0300, 0x0302, 0x0311};
    size_t                contexts   = (36 + sizeof(dialects) + 7) & ~(size_t)7;  // From the body, 8-aligned.
    size_t                body       = contexts + 8 + 38 + 2 + 8 + 6;
    uint8_t              *b          = begin(c, NEGOTIATE, 0, body);

    put16(b, 36);
    put16(b + 2, sizeof(dialects) / 2);
    put16(b + 4, 1);  // Signing enabled, not required.
    put32(b + 8, CAP_ENCRYPTION);
    base_memcpy(b + 12, c->client_guid, 16);
    put32(b + 28, (uint32_t)(HEADER + contexts));
    put16(b + 32, 2);

    for(size_t i = 0; i < sizeof(dialects) / 2; i++) put16(b + 36 + 2 * i, dialects[i]);

    // 3.1.1's contexts: pre-authentication integrity, SHA-512 with a random salt, padded to 8 bytes; then the ciphers,
    // GCM first.
    uint8_t *x = b + contexts;

    put16(x, CONTEXT_PREAUTH);
    put16(x + 2, 38);
    put16(x + 8, 1);
    put16(x + 10, 32);
    put16(x + 12, PREAUTH_SHA512);
    transport->random(transport->context, x + 14, 32);
    x += 8 + 38 + 2;
    put16(x, CONTEXT_ENCRYPTION);
    put16(x + 2, 6);
    put16(x + 8, 2);
    put16(x + 10, CIPHER_AES128_GCM);
    put16(x + 12, CIPHER_AES128_CCM);

    // The hash starts from zeros, with the request as it goes out and the answer as it comes.
    base_memset(c->preauth, 0, sizeof(c->preauth));
    smb_preauth_update(c->preauth, c->buffer + NETBIOS, HEADER + body);

    smb_status status = transact(c, body);

    if(status != SMB_STATUS_SUCCESS) return status;

    const uint8_t *r = body_of(c);

    if(!holds(c, HEADER, 64) || get16(r) != 65) return failed(c);

    c->dialect      = get16(r + 4);
    c->max_transact = get32(r + 28);
    c->max_read     = get32(r + 32);
    c->max_write    = get32(r + 36);
    c->server_time  = get64(r + 40);
    c->cipher       = CIPHER_AES128_CCM;

    if(c->dialect < 0x0202 || (c->dialect > 0x0302 && c->dialect != 0x0311)) return SMB_STATUS_NOT_SUPPORTED;

    c->signing_required = get16(r + 2) & 2;

    if(c->dialect != 0x0311) return SMB_STATUS_SUCCESS;

    smb_preauth_update(c->preauth, c->buffer + NETBIOS, c->length);

    // The server's contexts: its hash must be SHA-512, and its cipher, if any, one offered.
    uint32_t at    = get32(r + 60);
    uint16_t count = get16(r + 6);
    bool     hash  = false;

    c->cipher = 0;

    for(uint16_t i = 0; i < count; i++)
    {
        if(!holds(c, at, 8)) return failed(c);

        const uint8_t *context = c->buffer + NETBIOS + at;
        uint16_t       type = get16(context), length = get16(context + 2);

        if(!holds(c, at + 8, length)) return failed(c);

        if(type == CONTEXT_PREAUTH && length >= 6 && get16(context + 8) == 1 && get16(context + 12) == PREAUTH_SHA512)
            hash = true;
        else if(type == CONTEXT_ENCRYPTION && length >= 4 && get16(context + 8) == 1)
            c->cipher = get16(context + 10);

        at += (8 + length + 7) & ~7u;
    }

    if(!hash || (c->cipher && c->cipher != CIPHER_AES128_GCM && c->cipher != CIPHER_AES128_CCM)) return failed(c);

    return SMB_STATUS_SUCCESS;
}

smb_status smb_connect(smb_client *c, const smb_transport *transport, const char *user, const char *domain,
                       const char *password, const char *workstation)
{
    smb_status status = smb_negotiate(c, transport);

    if(status != SMB_STATUS_SUCCESS) return status;

    if(c->smb1) return smb1_session_setup(c, user, domain, password, workstation);

    const uint8_t *r;
    uint8_t       *b;

    // NTLMv2 through SPNEGO, in two rounds.
    smb_ntlm saved;
    uint8_t  token[SMB_NTLM_MESSAGE + 128];

    smb_ntlm_negotiate(&saved);

    size_t n = smb_spnego_init(saved.negotiate, saved.negotiate_length, token, sizeof(token));

    b = begin(c, SESSION_SETUP, 0, 24 + n);
    put16(b, 25);
    b[3] = 1;
    put16(b + 12, HEADER + 24);
    put16(b + 14, (uint16_t)n);
    base_memcpy(b + 24, token, n);

    // 3.1.1's session hash goes on from the connection's, over the logon's messages but its last answer.
    bool preauth = c->dialect == 0x0311;

    base_memcpy(c->session_preauth, c->preauth, sizeof(c->session_preauth));

    if(preauth) smb_preauth_update(c->session_preauth, c->buffer + NETBIOS, HEADER + 24 + n);

    status = transact(c, 24 + n);

    if(status != SMB_STATUS_MORE_PROCESSING_REQUIRED) return status == SMB_STATUS_SUCCESS ? failed(c) : status;

    if(preauth) smb_preauth_update(c->session_preauth, c->buffer + NETBIOS, c->length);

    c->session_id = get64(c->buffer + NETBIOS + 40);
    r             = body_of(c);

    const uint8_t *spnego;
    size_t         spnego_length;
    int            state;
    uint16_t       offset = get16(r + 4), length = get16(r + 6);

    if(!holds(c, offset, length) ||
       !smb_spnego_token(c->buffer + NETBIOS + offset, length, &spnego, &spnego_length, &state) ||
       !smb_ntlm_challenge(&saved, spnego, spnego_length))
        return failed(c);

    uint8_t authenticate[SMB_NTLM_MESSAGE], challenge[8];

    transport->random(transport->context, challenge, sizeof(challenge));
    n = smb_ntlm_authenticate(&saved, user, domain, password, workstation, challenge,
                              transport->filetime(transport->context), authenticate, sizeof(authenticate));

    if(!n) return SMB_STATUS_INVALID_PARAMETER;

    n = smb_spnego_response(authenticate, n, token, sizeof(token));
    b = begin(c, SESSION_SETUP, 0, 24 + n);
    put16(b, 25);
    b[3] = 1;
    put16(b + 12, HEADER + 24);
    put16(b + 14, (uint16_t)n);
    base_memcpy(b + 24, token, n);

    if(preauth) smb_preauth_update(c->session_preauth, c->buffer + NETBIOS, HEADER + 24 + n);

    if((status = transact(c, 24 + n)) != SMB_STATUS_SUCCESS) return status;

    r = body_of(c);

    c->guest = get16(r + 2) & 3;

    // SMB 3's keys, from NTLM's session key: a guest's or an anonymous session has none.
    if(!c->guest)
    {
        base_memcpy(c->ntlm_key, saved.session_key, 16);

        if(c->dialect == 0x0311)
        {
            // 3.1.1's, with the logon's hash for context; encryption's only when a cipher was agreed.
            const char *context = (const char *)c->session_preauth;

            smb_kdf(c->ntlm_key, "SMBSigningKey", 14, context, 64, c->signing_key);
            smb_kdf(c->ntlm_key, "SMBC2SCipherKey", 16, context, 64, c->encryption_key);
            c->keyed = true;
            smb_kdf(c->ntlm_key, "SMBS2CCipherKey", 16, context, 64, c->decryption_key);
            c->has_keys = c->cipher != 0;
        }
        else if(c->dialect >= 0x0300)
        {
            smb_kdf(c->ntlm_key, "SMB2AESCMAC", 12, "SmbSign", 8, c->signing_key);
            smb_kdf(c->ntlm_key, "SMB2AESCCM", 11, "ServerIn ", 10, c->encryption_key);
            smb_kdf(c->ntlm_key, "SMB2AESCCM", 11, "ServerOut", 10, c->decryption_key);
            c->has_keys = true;
        }
    }

    // A session the server wants encrypted is, from now on; a guest's cannot be.
    if(get16(r + 2) & SESSION_ENCRYPT_DATA)
    {
        if(!c->has_keys) return SMB_STATUS_NOT_SUPPORTED;

        c->encrypting = true;
    }

    // A guest's or an anonymous session has no key to sign with, and servers do not sign it: it goes unsigned, and the
    // server says whether it takes that.
    if(c->signing_required && !c->guest) c->signing = true;

    return SMB_STATUS_SUCCESS;
}

void smb_disconnect(smb_client *c)
{
    if(c->smb1)
    {
        smb1_disconnect(c);
        return;
    }

    if(!c->connected) return;

    uint8_t *b = begin(c, LOGOFF, 0, 4);

    put16(b, 4);
    transact(c, 4);
    c->connected = false;
}

/** Connects to a tree, which must be of the type @p wanted. */
static smb_status tree_connect(smb_client *c, const char *unc, uint8_t wanted, uint32_t *tree)
{
    uint8_t path[SMB_PATH_MAX * 2];
    size_t  n = smb_utf16(unc, path, sizeof(path));

    if(!n) return SMB_STATUS_OBJECT_NAME_INVALID;

    uint8_t *b = begin(c, TREE_CONNECT, 0, 8 + n);

    put16(b, 9);
    put16(b + 4, HEADER + 8);
    put16(b + 6, (uint16_t)n);
    base_memcpy(b + 8, path, n);

    smb_status status = transact(c, 8 + n);

    if(status != SMB_STATUS_SUCCESS) return status;

    if(body_of(c)[2] != wanted) return SMB_STATUS_BAD_NETWORK_NAME;

    *tree = get32(c->buffer + NETBIOS + 36);

    // A share the server wants encrypted has the session's messages encrypted from now on, which SMB 3 allows.
    if(get32(body_of(c) + 4) & SHARE_ENCRYPT_DATA)
    {
        if(!c->has_keys)
        {
            smb_tree_disconnect(c, *tree);
            return SMB_STATUS_NOT_SUPPORTED;
        }

        c->encrypting = true;
    }

    return SMB_STATUS_SUCCESS;
}

// Only disks for drives: not printers, nor named pipes.
smb_status smb_tree_connect(smb_client *c, const char *unc, uint32_t *tree)
{ return c->smb1 ? smb1_tree_connect(c, unc, SMB_TREE_DISK, tree) : tree_connect(c, unc, SMB_TREE_DISK, tree); }

smb_status smb_tree_connect_printer(smb_client *c, const char *unc, uint32_t *tree)
{ return c->smb1 ? smb1_tree_connect(c, unc, SMB_TREE_PRINT, tree) : tree_connect(c, unc, SMB_TREE_PRINT, tree); }

smb_status smb_tree_connect_ipc(smb_client *c, const char *unc, uint32_t *tree)
{ return c->smb1 ? smb1_tree_connect(c, unc, SMB_TREE_PIPE, tree) : tree_connect(c, unc, SMB_TREE_PIPE, tree); }

void smb_tree_disconnect(smb_client *c, uint32_t tree)
{
    if(c->smb1)
    {
        smb1_tree_disconnect(c, tree);
        return;
    }

    uint8_t *b = begin(c, TREE_DISCONNECT, tree, 4);

    put16(b, 4);
    transact(c, 4);
}

smb_status smb_create(smb_client *c, uint32_t tree, const char *path, uint32_t access, uint32_t attributes,
                      uint32_t disposition, uint32_t options, smb_fid *fid, smb_file_info *info)
{
    // Shared for reading, writing and deleting: DOS64 keeps its own sharing, but for its programs' files.
    return smb_create_shared(c, tree, path, access, SMB_FILE_SHARE_READ | SMB_FILE_SHARE_WRITE | SMB_FILE_SHARE_DELETE,
                             attributes, disposition, options, fid, info);
}

smb_status smb_create_shared(smb_client *c, uint32_t tree, const char *path, uint32_t access, uint32_t share,
                             uint32_t attributes, uint32_t disposition, uint32_t options, smb_fid *fid,
                             smb_file_info *info)
{
    if(c->smb1) return smb1_create(c, tree, path, access, share, attributes, disposition, options, fid, info);

    uint8_t name[SMB_PATH_MAX * 2];
    bool    ok;
    size_t  n = path16(path, name, sizeof(name), &ok);

    if(!ok) return SMB_STATUS_OBJECT_NAME_INVALID;

    // The buffer has a byte at least, even for the root's empty name.
    uint8_t *b = begin(c, CREATE, tree, 56 + (n ? n : 1));

    put16(b, 57);
    put32(b + 4, 2);  // Impersonation.
    put32(b + 24, access);
    put32(b + 28, attributes);
    put32(b + 32, share);
    put32(b + 36, disposition);
    put32(b + 40, options);
    put16(b + 44, HEADER + 56);
    put16(b + 46, (uint16_t)n);
    base_memcpy(b + 56, name, n);

    smb_status status = transact(c, 56 + (n ? n : 1));

    if(status != SMB_STATUS_SUCCESS) return status;

    const uint8_t *r = body_of(c);

    if(!holds(c, HEADER, 88)) return failed(c);

    fid->persistent = get64(r + 64);
    fid->volatile_  = get64(r + 72);

    if(info)
    {
        base_memset(info, 0, sizeof(*info));
        info->created    = get64(r + 8);
        info->accessed   = get64(r + 16);
        info->written    = get64(r + 24);
        info->changed    = get64(r + 32);
        info->size       = get64(r + 48);
        info->attributes = get32(r + 56);
    }

    return SMB_STATUS_SUCCESS;
}

static void put_fid(uint8_t *p, smb_fid fid)
{
    put64(p, fid.persistent);
    put64(p + 8, fid.volatile_);
}

smb_status smb_close(smb_client *c, uint32_t tree, smb_fid fid)
{
    if(c->smb1) return smb1_close(c, tree, fid);

    uint8_t *b = begin(c, CLOSE, tree, 24);

    put16(b, 24);
    put_fid(b + 8, fid);
    return transact(c, 24);
}

smb_status smb_read(smb_client *c, uint32_t tree, smb_fid fid, uint64_t offset, void *buffer, size_t length,
                    size_t *done)
{
    if(c->smb1) return smb1_read(c, tree, fid, offset, buffer, length, done);

    *done = 0;

    if(length > SMB_MAX_IO) length = SMB_MAX_IO;

    if(c->max_read && length > c->max_read) length = c->max_read;

    uint8_t *b = begin(c, READ, tree, 49);

    put16(b, 49);
    b[2] = 0x50;  // Padding: the data where the response's buffer starts.
    put32(b + 4, (uint32_t)length);
    put64(b + 8, offset);
    put_fid(b + 16, fid);

    smb_status status = transact(c, 49);

    if(status == SMB_STATUS_END_OF_FILE) return SMB_STATUS_SUCCESS;

    if(status != SMB_STATUS_SUCCESS) return status;

    const uint8_t *r     = body_of(c);
    uint8_t        at    = r[2];
    uint32_t       count = get32(r + 4);

    if(count > length || !holds(c, at, count)) return failed(c);

    base_memcpy(buffer, c->buffer + NETBIOS + at, count);
    *done = count;
    return SMB_STATUS_SUCCESS;
}

smb_status smb_write(smb_client *c, uint32_t tree, smb_fid fid, uint64_t offset, const void *buffer, size_t length,
                     size_t *done)
{
    if(c->smb1) return smb1_write(c, tree, fid, offset, buffer, length, done);

    *done = 0;

    if(length > SMB_MAX_IO) length = SMB_MAX_IO;

    if(c->max_write && length > c->max_write) length = c->max_write;

    uint8_t *b = begin(c, WRITE, tree, 48 + length);

    put16(b, 49);
    put16(b + 2, HEADER + 48);
    put32(b + 4, (uint32_t)length);
    put64(b + 8, offset);
    put_fid(b + 16, fid);
    base_memcpy(b + 48, buffer, length);

    smb_status status = transact(c, 48 + (length ? length : 1));

    if(status != SMB_STATUS_SUCCESS) return status;

    *done = get32(body_of(c) + 4);
    return SMB_STATUS_SUCCESS;
}

smb_status smb_lock(smb_client *c, uint32_t tree, smb_fid fid, uint64_t start, uint64_t length, bool lock)
{
    if(c->smb1) return smb1_lock(c, tree, fid, start, length, lock);

    uint8_t *b = begin(c, LOCK, tree, 48);

    put16(b, 48);
    put16(b + 2, 1);
    put_fid(b + 8, fid);
    put64(b + 24, start);
    put64(b + 32, length);
    // DOS's locks do not wait, and are exclusive.
    put32(b + 40, lock ? SMB2_LOCKFLAG_EXCLUSIVE | SMB2_LOCKFLAG_FAIL_IMMEDIATELY : SMB2_LOCKFLAG_UNLOCK);
    return transact(c, 48);
}

smb_status smb_flush(smb_client *c, uint32_t tree, smb_fid fid)
{
    if(c->smb1) return smb1_flush(c, tree, fid);

    uint8_t *b = begin(c, FLUSH, tree, 24);

    put16(b, 24);
    put_fid(b + 8, fid);
    return transact(c, 24);
}

smb_status smb_list(smb_client *c, uint32_t tree, smb_fid fid, const char *pattern, smb_entry_visitor visit,
                    void *context)
{
    if(c->smb1) return smb1_list(c, tree, fid, pattern, visit, context);

    uint8_t name[SMB_NAME_MAX * 2];
    size_t  n = smb_utf16(pattern, name, sizeof(name));

    if(!n) return SMB_STATUS_OBJECT_NAME_INVALID;

    for(bool first = true;; first = false)
    {
        uint8_t *b = begin(c, QUERY_DIRECTORY, tree, 32 + n);

        put16(b, 33);
        b[2] = FILE_BOTH_DIRECTORY;
        b[3] = first ? 1 : 0;  // RESTART_SCANS the first time.
        put_fid(b + 8, fid);
        put16(b + 24, HEADER + 32);
        put16(b + 26, (uint16_t)n);
        put32(b + 28, SMB_MAX_IO);
        base_memcpy(b + 32, name, n);

        smb_status status = transact(c, 32 + n);

        if(status == SMB_STATUS_NO_MORE_FILES) return SMB_STATUS_SUCCESS;

        if(status != SMB_STATUS_SUCCESS) return status;

        const uint8_t *r      = body_of(c);
        uint16_t       offset = get16(r + 2);
        uint32_t       length = get32(r + 4);

        if(!holds(c, offset, length)) return failed(c);

        const uint8_t *e = c->buffer + NETBIOS + offset, *end = e + length;

        // FILE_BOTH_DIR_INFORMATION entries, each 8-byte aligned, chained by NextEntryOffset.
        for(;;)
        {
            if(end - e < 94) return failed(c);

            smb_file_info info = {0};
            uint32_t      next = get32(e), name_length = get32(e + 60);

            if((size_t)(end - e) < 94 + (size_t)name_length) return failed(c);

            info.created    = get64(e + 8);
            info.accessed   = get64(e + 16);
            info.written    = get64(e + 24);
            info.changed    = get64(e + 32);
            info.size       = get64(e + 40);
            info.attributes = get32(e + 56);

            if(!smb_utf8(e + 94, name_length, info.name, sizeof(info.name)) ||
               !smb_utf8(e + 70, e[68] <= 24 ? e[68] : 24, info.short_name, sizeof(info.short_name)))
                return failed(c);

            if(!visit(context, &info)) return SMB_STATUS_SUCCESS;

            if(next == 0 || (size_t)(end - e) <= next) break;

            e += next;
        }
    }
}

static smb_status query(smb_client *c, uint32_t tree, smb_fid fid, uint8_t type, uint8_t class_, size_t want)
{
    uint8_t *b = begin(c, QUERY_INFO, tree, 40);

    put16(b, 41);
    b[2] = type;
    b[3] = class_;
    put32(b + 4, 4096);
    put16(b + 8, HEADER + 40);
    put_fid(b + 24, fid);

    smb_status status = transact(c, 40);

    if(status == STATUS_BUFFER_OVERFLOW) status = SMB_STATUS_SUCCESS;

    if(status != SMB_STATUS_SUCCESS) return status;

    const uint8_t *r = body_of(c);

    if(get32(r + 4) < want || !holds(c, get16(r + 2), want)) return failed(c);

    return SMB_STATUS_SUCCESS;
}

static const uint8_t *query_data(const smb_client *c) { return c->buffer + NETBIOS + get16(body_of(c) + 2); }

smb_status smb_query(smb_client *c, uint32_t tree, smb_fid fid, smb_file_info *info)
{
    if(c->smb1) return smb1_query(c, tree, fid, info);

    smb_status status = query(c, tree, fid, INFO_FILE, FILE_NETWORK_OPEN, 56);

    if(status != SMB_STATUS_SUCCESS) return status;

    const uint8_t *d = query_data(c);

    base_memset(info, 0, sizeof(*info));
    info->created    = get64(d);
    info->accessed   = get64(d + 8);
    info->written    = get64(d + 16);
    info->changed    = get64(d + 24);
    info->size       = get64(d + 40);
    info->attributes = get32(d + 48);
    return SMB_STATUS_SUCCESS;
}

static smb_status set_info(smb_client *c, uint32_t tree, smb_fid fid, uint8_t class_, const uint8_t *data,
                           size_t length)
{
    uint8_t *b = begin(c, SET_INFO, tree, 32 + length);

    put16(b, 33);
    b[2] = INFO_FILE;
    b[3] = class_;
    put32(b + 4, (uint32_t)length);
    put16(b + 8, HEADER + 32);
    put_fid(b + 16, fid);
    base_memcpy(b + 32, data, length);
    return transact(c, 32 + length);
}

smb_status smb_set_basic(smb_client *c, uint32_t tree, smb_fid fid, uint64_t created, uint64_t accessed,
                         uint64_t written, uint32_t attributes)
{
    if(c->smb1) return smb1_set_basic(c, tree, fid, created, accessed, written, attributes);

    uint8_t d[40] = {0};

    put64(d, created);
    put64(d + 8, accessed);
    put64(d + 16, written);
    put32(d + 32, attributes);
    return set_info(c, tree, fid, FILE_BASIC, d, sizeof(d));
}

smb_status smb_set_size(smb_client *c, uint32_t tree, smb_fid fid, uint64_t size)
{
    if(c->smb1) return smb1_set_size(c, tree, fid, size);

    uint8_t d[8];

    put64(d, size);
    return set_info(c, tree, fid, FILE_END_OF_FILE, d, sizeof(d));
}

smb_status smb_rename(smb_client *c, uint32_t tree, smb_fid fid, const char *path, bool replace)
{
    if(c->smb1) return smb1_rename(c, tree, fid, path, replace);

    uint8_t d[20 + SMB_PATH_MAX * 2] = {0};
    bool    ok;
    size_t  n = path16(path, d + 20, sizeof(d) - 20, &ok);

    if(!ok || !n) return SMB_STATUS_OBJECT_NAME_INVALID;

    d[0] = replace ? 1 : 0;
    put32(d + 16, (uint32_t)n);
    return set_info(c, tree, fid, FILE_RENAME, d, 20 + n);
}

smb_status smb_set_delete(smb_client *c, uint32_t tree, smb_fid fid)
{
    if(c->smb1) return smb1_set_delete(c, tree, fid);

    const uint8_t d[1] = {1};

    return set_info(c, tree, fid, FILE_DISPOSITION, d, sizeof(d));
}

smb_status smb_fs_query(smb_client *c, uint32_t tree, smb_fid fid, smb_fs_info *info)
{
    if(c->smb1) return smb1_fs_query(c, tree, info);

    base_memset(info, 0, sizeof(*info));

    smb_status status = query(c, tree, fid, INFO_FILESYSTEM, FS_FULL_SIZE, 32);

    if(status != SMB_STATUS_SUCCESS) return status;

    const uint8_t *d = query_data(c);

    info->total_units      = get64(d);
    info->free_units       = get64(d + 8);
    info->sectors_per_unit = get32(d + 24);
    info->bytes_per_sector = get32(d + 28);

    // The label is a nicety: a server without it still serves.
    if(query(c, tree, fid, INFO_FILESYSTEM, FS_VOLUME, 18) == SMB_STATUS_SUCCESS)
    {
        d = query_data(c);

        uint32_t label = get32(d + 12);

        info->serial = get32(d + 8);

        if(label <= 128 && holds(c, get16(body_of(c) + 2), 18 + label))
            smb_utf8(d + 18, label, info->label, sizeof(info->label));
    }

    return SMB_STATUS_SUCCESS;
}

#define EPOCH_DIFFERENCE 11644473600LL  ///< Seconds from 1601 to 1970.

int64_t smb_filetime_to_unix(uint64_t filetime) { return (int64_t)(filetime / 10000000) - EPOCH_DIFFERENCE; }

uint64_t smb_unix_to_filetime(int64_t seconds) { return (uint64_t)(seconds + EPOCH_DIFFERENCE) * 10000000; }