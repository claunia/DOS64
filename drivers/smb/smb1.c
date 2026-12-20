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
 * @file smb1.c
 * @brief SMB1's NT LM 0.12 dialect for the SMB client, for servers that speak nothing newer.
 *
 * Written from Microsoft's MS-CIFS and MS-SMB. smb2.c's functions hand a connection here when the server chose
 * NT LM 0.12 in answer to a NEGOTIATE that offered SMB2's wildcard too, so that the redirector, NET and DCE/RPC work
 * through the same calls. Unicode names and NT status codes are asked for. NTLMv2 logs on through extended security
 * (SPNEGO), as for SMB2, or, with a server without it, by SESSION_SETUP's LMv2 and NTLMv2 responses to the challenge
 * NEGOTIATE gave. A server that requires signing gets each request after the logon signed with MD5 under the session's
 * MAC key and a sequence number, and its signed answers checked (MS-CIFS 3.1.5.1).
 * Files are opened with NT_CREATE_ANDX, read and written with READ_ANDX and WRITE_ANDX (large ones when the server
 * can), and described and changed through TRANS2's QUERY_FILE_INFORMATION and SET_FILE_INFORMATION; renaming uses
 * the FILE_RENAME_INFORMATION pass-through level within a directory, and RENAME by names into another. SMB1 lists a
 * directory by its name, not by an open handle: the paths of the files opened last are kept, and FIND_FIRST2 and
 * FIND_NEXT2 search a directory's. A TRANS2 answer must come in one
 * message, which the largest data asked for keeps it to. One request is outstanding at a time.
 */

#include <base/string.h>
#include <smb/crypto.h>
#include <smb/ntlm.h>
#include "smb2.h"

#include "smb1.h"

#define NETBIOS 4
#define HEADER  32
#define WORDS   (HEADER + 1)  ///< Where the words start, from the header.

#define CLOSE           0x04
#define RENAME          0x07
#define FLUSH           0x05
#define TRANSACTION2    0x32
#define FIND_CLOSE2     0x34
#define TREE_DISCONNECT 0x71
#define NEGOTIATE       0x72
#define SESSION_SETUP   0x73
#define LOGOFF          0x74
#define TREE_CONNECT    0x75
#define READ_ANDX       0x2E
#define WRITE_ANDX      0x2F
#define NT_CREATE_ANDX  0xA2
#define LOCKING_ANDX    0x24
#define NO_ANDX         0xFF

#define FLAGS_RESPONSE           0x80
#define FLAGS_CASELESS           0x18    ///< Case-insensitive, canonical names.
#define FLAGS2_REQUEST           0xC841  ///< Unicode, NT status, extended security, long names.
#define FLAGS2_EXTENDED_SECURITY 0x0800

#define CAP_UNICODE            0x00000004u
#define CAP_LARGE_FILES        0x00000008u
#define CAP_NT_SMBS            0x00000010u
#define CAP_STATUS32           0x00000040u
#define CAP_INFOLEVEL_PASSTHRU 0x00002000u
#define CAP_LARGE_READX        0x00004000u
#define CAP_LARGE_WRITEX       0x00008000u
#define CAP_EXTENDED_SECURITY  0x80000000u
#define CLIENT_CAPABILITIES                                                                            \
    (CAP_UNICODE | CAP_LARGE_FILES | CAP_NT_SMBS | CAP_STATUS32 | CAP_LARGE_READX | CAP_LARGE_WRITEX | \
     CAP_EXTENDED_SECURITY)

#define SECURITY_SIGNATURES_REQUIRED 0x08
#define FLAGS2_SIGNATURE             0x0004
#define SIGNATURE                    14  ///< Where the 8-byte signature is, in the header.

#define FIND_FIRST2            0x0001
#define FIND_NEXT2             0x0002
#define QUERY_FS_INFORMATION   0x0003
#define QUERY_FILE_INFORMATION 0x0007
#define SET_FILE_INFORMATION   0x0008

#define FIND_CLOSE_AT_EOS    0x0002
#define FIND_CONTINUE        0x0008
#define FIND_BOTH_DIRECTORY  0x0104
#define QUERY_FILE_ALL       0x0107
#define QUERY_FS_VOLUME      0x0102
#define QUERY_FS_SIZE        0x0103
#define SET_FILE_BASIC       0x0101
#define SET_FILE_DISPOSITION 0x0102
#define SET_FILE_END_OF_FILE 0x0104
#define SET_FILE_RENAME      1010  ///< FILE_RENAME_INFORMATION, passed through.

#define CLIENT_BUFFER 0xFFFF  ///< The largest message the client takes, as SESSION_SETUP tells the server.
#define TRANS_DATA    60000   ///< The most data a TRANS2 answer is asked for, so that it comes in one message.
#define LARGE_IO 61440  ///< READ_ANDX's and WRITE_ANDX's most when large: 16-bit counts, which pipes heed, hold it.
#define PID      0xFEFF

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

static uint8_t *header_of(smb_client *c) { return c->buffer + NETBIOS; }

/** Starts a request: the header, @p words words cleared; returns the words. Its bytes follow them and ByteCount. */
static uint8_t *begin(smb_client *c, uint8_t command, uint32_t tree, uint8_t words)
{
    uint8_t *h = header_of(c);

    base_memset(h, 0, WORDS + 2u * words + 2);
    h[0] = 0xFF;
    h[1] = 'S';
    h[2] = 'M';
    h[3] = 'B';
    h[4] = command;
    h[9] = FLAGS_CASELESS;
    put16(h + 10, c->smb1 && !c->extended ? FLAGS2_REQUEST & ~FLAGS2_EXTENDED_SECURITY : FLAGS2_REQUEST);
    put16(h + 24, (uint16_t)tree);
    put16(h + 26, PID);
    put16(h + 28, c->uid);
    h[32] = words;
    return h + WORDS;
}

/** Where a request's bytes start, from the header: always odd, as the header and WordCount are 33 bytes. */
static size_t bytes_at(uint8_t words) { return WORDS + 2u * words + 2; }

static smb_status failed(smb_client *c)
{
    c->connected = false;
    return SMB_STATUS_CONNECTION_FAILED;
}

/** Receives a message into c->buffer, past its NetBIOS header: its length, or 0 when the connection failed. */
static size_t receive_message(smb_client *c)
{
    const smb_transport *t = c->transport;
    uint8_t              nb[NETBIOS];

    if(!t->receive(t->context, nb, NETBIOS)) return 0;

    size_t size = (size_t)nb[1] << 16 | (size_t)nb[2] << 8 | nb[3];

    // A keep-alive carries nothing.
    if(nb[0] == 0x85 && size == 0) return receive_message(c);

    if(nb[0] != 0 || size < HEADER + 3 || size > sizeof(c->buffer) - NETBIOS) return 0;

    if(!t->receive(t->context, header_of(c), size)) return 0;

    return size;
}

/**
 * SMB1's signature of the message of @p length bytes at @p h with sequence number @p sequence: the first 8 bytes of
 * MD5 over the MAC key and the message, whose signature field holds the sequence number meanwhile.
 */
static void sign(smb_client *c, uint8_t *h, size_t length, uint32_t sequence, uint8_t out[8])
{
    uint8_t saved[8], digest[16];
    smb_md  md;

    base_memcpy(saved, h + SIGNATURE, 8);
    base_memset(h + SIGNATURE, 0, 8);
    put32(h + SIGNATURE, sequence);
    smb_md5_init(&md);
    smb_md_update(&md, c->mac_key, c->mac_length);
    smb_md_update(&md, h, length);
    smb_md_final(&md, digest);
    base_memcpy(h + SIGNATURE, saved, 8);
    base_memcpy(out, digest, 8);
}

/**
 * Starts signing once the logon succeeded, when the server requires it. An anonymous or guest session has no key to
 * sign with, and servers do not sign it: it goes unsigned, and the server says whether it takes that.
 */
static bool start_signing(smb_client *c, const uint8_t *key, size_t length)
{
    if(!c->signing_required || c->guest || !length) return true;

    if(length > sizeof(c->mac_key)) return false;

    base_memcpy(c->mac_key, key, length);
    c->mac_length = length;
    c->sequence   = 2;  // The logon's request and answer were 0 and 1.
    c->signing    = true;
    return true;
}

/** Sends a request of @p words and @p bytes bytes, and waits for its answer: the status. */
static smb_status transact(smb_client *c, uint8_t words, size_t bytes)
{
    const smb_transport *t      = c->transport;
    uint8_t             *h      = header_of(c);
    size_t               length = bytes_at(words) + bytes;
    uint16_t             mid    = c->mid++;

    if(!c->connected) return SMB_STATUS_CONNECTION_FAILED;

    put16(h + 30, mid);
    put16(h + WORDS + 2u * words, (uint16_t)bytes);  // A large write's is its low bits, as servers ignore it.
    c->buffer[0] = 0;
    c->buffer[1] = (uint8_t)(length >> 16);
    c->buffer[2] = (uint8_t)(length >> 8);
    c->buffer[3] = (uint8_t)length;

    uint8_t  command  = h[4];
    uint32_t sequence = c->sequence;

    // Signed with this request's sequence number; its answer has the next.
    if(c->signing)
    {
        put16(h + 10, get16(h + 10) | FLAGS2_SIGNATURE);
        sign(c, h, length, sequence, h + SIGNATURE);
        c->sequence += 2;
    }

    if(!t->send(t->context, c->buffer, NETBIOS + length)) return failed(c);

    for(;;)
    {
        size_t size = receive_message(c);

        if(!size) return failed(c);

        if(h[0] != 0xFF || h[1] != 'S' || h[2] != 'M' || h[3] != 'B' || !(h[9] & FLAGS_RESPONSE)) return failed(c);

        // Oplock breaks and other messages are not this one's answer.
        if(get16(h + 30) != mid || h[4] != command) continue;

        c->length = size;

        if(size < WORDS + 2u * h[32] + 2) return failed(c);

        // A signed answer whose signature is not this session's is not the server's.
        if(c->signing && get16(h + 10) & FLAGS2_SIGNATURE)
        {
            uint8_t expected[8];

            sign(c, h, size, sequence + 1, expected);

            if(base_memcmp(expected, h + SIGNATURE, 8)) return failed(c);
        }

        return get32(h + 5);
    }
}

/** The answer's words and bytes, and how many there are. */
static const uint8_t *words_of(smb_client *c) { return header_of(c) + WORDS; }

static uint8_t word_count(smb_client *c) { return header_of(c)[32]; }

static size_t byte_count(smb_client *c) { return get16(header_of(c) + WORDS + 2u * word_count(c)); }

static const uint8_t *bytes_of(smb_client *c) { return header_of(c) + bytes_at(word_count(c)); }

/** Whether the answer holds @p length bytes at @p offset from its header. */
static bool holds(const smb_client *c, size_t offset, size_t length)
{ return offset + length <= c->length && offset + length >= offset; }

/** Writes @p path as SMB1 wants it at @p out: UTF-16 from a '\', '\' between names, and a terminator. */
static size_t path16(const char *path, uint8_t *out, size_t size)
{
    char   copy[SMB_PATH_MAX];
    size_t n = 0;

    copy[n++] = '\\';

    while(*path == '\\' || *path == '/') path++;

    for(; *path && n + 1 < sizeof(copy); path++) copy[n++] = *path == '/' ? '\\' : *path;

    while(n > 1 && copy[n - 1] == '\\') n--;

    copy[n] = '\0';

    size_t length = smb_utf16(copy, out, size);

    if(!length || length + 2 > size) return 0;

    out[length]     = 0;
    out[length + 1] = 0;
    return length + 2;
}

smb_status smb1_negotiate(smb_client *c, bool *smb2)
{
    static const char dialects[] = "\2NT LM 0.12\0\2SMB 2.???\0";

    *smb2 = false;

    uint8_t *w = begin(c, NEGOTIATE, 0, 0);

    base_memcpy(w + 2, dialects, sizeof(dialects) - 1);

    // The answer may be SMB2's: it is read here, not through transact().
    const smb_transport *t      = c->transport;
    uint8_t             *h      = header_of(c);
    size_t               length = bytes_at(0) + sizeof(dialects) - 1;

    put16(w, sizeof(dialects) - 1);
    c->buffer[0] = 0;
    c->buffer[1] = (uint8_t)(length >> 16);
    c->buffer[2] = (uint8_t)(length >> 8);
    c->buffer[3] = (uint8_t)length;
    c->mid       = 1;

    if(!t->send(t->context, c->buffer, NETBIOS + length)) return failed(c);

    size_t size = receive_message(c);

    if(!size) return failed(c);

    c->length = size;

    if(h[0] == 0xFE && h[1] == 'S' && h[2] == 'M' && h[3] == 'B')
    {
        // SMB2's answer, its dialect the wildcard: the client now negotiates SMB2 itself, as its message 1.
        if(size < 64 + 6 || get16(h + 12) != 0 || get16(h + 64 + 4) != 0x02FF) return SMB_STATUS_NOT_SUPPORTED;

        c->message_id = 1;
        *smb2         = true;
        return SMB_STATUS_SUCCESS;
    }

    if(h[0] != 0xFF || h[1] != 'S' || h[2] != 'M' || h[3] != 'B' || h[4] != NEGOTIATE) return failed(c);

    if(get32(h + 5) != SMB_STATUS_SUCCESS) return get32(h + 5);

    const uint8_t *r = words_of(c);

    // NT LM 0.12's answer has 17 words; its first says which dialect, 0 for NT LM 0.12.
    if(word_count(c) != 17 || !holds(c, bytes_at(17), 0) || get16(r) != 0) return SMB_STATUS_NOT_SUPPORTED;

    c->smb1         = true;
    c->dialect      = SMB_DIALECT_NT1;
    c->max_buffer   = get32(r + 7);
    c->session_key  = get32(r + 15);
    c->capabilities = get32(r + 19);
    c->server_time  = get64(r + 23);
    c->max_read     = c->capabilities & CAP_LARGE_READX ? LARGE_IO : c->max_buffer - 64;
    c->max_write    = c->capabilities & CAP_LARGE_WRITEX ? LARGE_IO : c->max_buffer - 72;

    if(c->max_buffer < 1024) return SMB_STATUS_NOT_SUPPORTED;

    c->signing_required = r[2] & SECURITY_SIGNATURES_REQUIRED;

    // Without extended security the server's challenge comes here, before the domain's name.
    c->extended = c->capabilities & CAP_EXTENDED_SECURITY;

    if(!c->extended)
    {
        if(r[33] != 8 || byte_count(c) < 8 || !holds(c, bytes_at(17), 8)) return SMB_STATUS_NOT_SUPPORTED;

        base_memcpy(c->challenge, bytes_of(c), 8);
    }

    return SMB_STATUS_SUCCESS;
}

/** One SESSION_SETUP_ANDX with a security blob: its status; the server's blob in @p blob. */
static smb_status session_setup(smb_client *c, const uint8_t *token, size_t n, const uint8_t **blob,
                                size_t *blob_length)
{
    static const char native[] = "DOS64";
    uint8_t          *w        = begin(c, SESSION_SETUP, 0, 12);
    uint8_t          *b        = header_of(c) + bytes_at(12);

    w[0] = NO_ANDX;
    put16(w + 4, CLIENT_BUFFER);
    put16(w + 6, 1);  // One request at a time.
    put32(w + 10, c->session_key);
    put16(w + 14, (uint16_t)n);
    put32(w + 20, CLIENT_CAPABILITIES);
    base_memcpy(b, token, n);

    // The native OS and LAN manager names: Unicode, from an even place.
    size_t at = n + ((bytes_at(12) + n) & 1);

    for(int name = 0; name < 2; name++)
    {
        size_t length = smb_utf16(native, b + at, 64);

        at += length;
        b[at++] = 0;
        b[at++] = 0;
    }

    smb_status status = transact(c, 12, at);

    if(status != SMB_STATUS_SUCCESS && status != SMB_STATUS_MORE_PROCESSING_REQUIRED) return status;

    c->uid = get16(header_of(c) + 28);

    const uint8_t *r = words_of(c);

    if(word_count(c) != 4) return failed(c);

    size_t length = get16(r + 6);

    if(length > byte_count(c) || !holds(c, bytes_at(4), length)) return failed(c);

    c->guest     = get16(r + 4) & 1;
    *blob        = bytes_of(c);
    *blob_length = length;
    return status;
}

/** Puts @p text at @p out as Unicode with its terminator: the bytes written. */
static size_t put_string16(const char *text, uint8_t *out, size_t size)
{
    size_t length = *text ? smb_utf16(text, out, size - 2) : 0;

    out[length]     = 0;
    out[length + 1] = 0;
    return length + 2;
}

/**
 * Logs on without extended security: the LMv2 and NTLMv2 responses to the challenge NEGOTIATE gave, in
 * SESSION_SETUP_ANDX's passwords (MS-CIFS 2.2.4.53, MS-NLMP 3.3.2); an empty user and password log on anonymously.
 */
static smb_status session_setup_challenge(smb_client *c, const char *user, const char *domain, const char *password)
{
    const smb_transport *transport = c->transport;
    uint8_t             *w         = begin(c, SESSION_SETUP, 0, 13);
    uint8_t             *b         = header_of(c) + bytes_at(13);
    size_t               lm_length = 0, nt_length = 0;

    w[0] = NO_ANDX;
    put16(w + 4, CLIENT_BUFFER);
    put16(w + 6, 1);
    put32(w + 10, c->session_key);
    put32(w + 22, CLIENT_CAPABILITIES & ~CAP_EXTENDED_SECURITY);

    if(*user || *password)
    {
        uint8_t  key[16], proof[16], session_key[16], client_challenge[8];
        uint8_t *blob = b + 24 + 16;

        transport->random(transport->context, client_challenge, sizeof(client_challenge));

        // The blob: version 1, the time, the client's challenge, and an empty list of target information.
        base_memset(blob, 0, 32);
        blob[0] = blob[1] = 1;
        put64(blob + 8, transport->filetime(transport->context));
        base_memcpy(blob + 16, client_challenge, 8);

        smb_ntowfv2(user, domain, password, key);
        smb_ntlmv2_response(key, c->challenge, blob, 32, proof, session_key);

        // Signing's key: the session key, then the NTLMv2 response (MS-CIFS 3.2.5.3).
        base_memcpy(c->mac_key, session_key, 16);
        base_memcpy(c->mac_key + 16, proof, 16);
        base_memcpy(c->mac_key + 32, blob, 32);
        smb_lmv2_response(key, c->challenge, client_challenge, b);
        base_memcpy(b + 24, proof, 16);
        lm_length = 24;
        nt_length = 16 + 32;
    }

    put16(w + 14, (uint16_t)lm_length);
    put16(w + 16, (uint16_t)nt_length);

    // The names, Unicode from an even place: the account, its domain, then the native OS and LAN manager.
    size_t at = lm_length + nt_length;

    at += (bytes_at(13) + at) & 1;
    at += put_string16(user, b + at, SMB_PATH_MAX);
    at += put_string16(domain, b + at, SMB_PATH_MAX);
    at += put_string16("DOS64", b + at, 64);
    at += put_string16("DOS64", b + at, 64);

    smb_status status = transact(c, 13, at);

    if(status != SMB_STATUS_SUCCESS) return status;

    if(word_count(c) < 3) return failed(c);

    c->uid   = get16(header_of(c) + 28);
    c->guest = get16(words_of(c) + 4) & 1;

    uint8_t key[64];

    base_memcpy(key, c->mac_key, sizeof(key));
    return start_signing(c, key, lm_length ? 64 : 0) ? SMB_STATUS_SUCCESS : SMB_STATUS_NOT_SUPPORTED;
}

smb_status smb1_session_setup(smb_client *c, const char *user, const char *domain, const char *password,
                              const char *workstation)
{
    if(!c->extended)
        return session_setup_challenge(c, user ? user : "", domain ? domain : "", password ? password : "");

    const smb_transport *transport = c->transport;
    smb_ntlm             saved;
    uint8_t              token[SMB_NTLM_MESSAGE + 128];
    const uint8_t       *blob;
    size_t               blob_length;

    // NTLMv2 through SPNEGO, in two rounds, as SMB2 does.
    smb_ntlm_negotiate(&saved);

    size_t     n      = smb_spnego_init(saved.negotiate, saved.negotiate_length, token, sizeof(token));
    smb_status status = session_setup(c, token, n, &blob, &blob_length);

    if(status != SMB_STATUS_MORE_PROCESSING_REQUIRED) return status == SMB_STATUS_SUCCESS ? failed(c) : status;

    const uint8_t *spnego;
    size_t         spnego_length;
    int            state;

    if(!smb_spnego_token(blob, blob_length, &spnego, &spnego_length, &state) ||
       !smb_ntlm_challenge(&saved, spnego, spnego_length))
        return failed(c);

    uint8_t authenticate[SMB_NTLM_MESSAGE], challenge[8];

    transport->random(transport->context, challenge, sizeof(challenge));
    n = smb_ntlm_authenticate(&saved, user, domain, password, workstation, challenge,
                              transport->filetime(transport->context), authenticate, sizeof(authenticate));

    if(!n) return SMB_STATUS_INVALID_PARAMETER;

    n = smb_spnego_response(authenticate, n, token, sizeof(token));

    if((status = session_setup(c, token, n, &blob, &blob_length)) != SMB_STATUS_SUCCESS) return status;

    // Under extended security, signing's key is NTLM's session key alone; an anonymous logon has none.
    bool anonymous = (!user || !*user) && (!password || !*password);

    return start_signing(c, saved.session_key, anonymous ? 0 : 16) ? SMB_STATUS_SUCCESS : SMB_STATUS_NOT_SUPPORTED;
}

void smb1_disconnect(smb_client *c)
{
    if(!c->connected) return;

    uint8_t *w = begin(c, LOGOFF, 0, 2);

    w[0] = NO_ANDX;
    transact(c, 2, 0);
    c->connected = false;
}

smb_status smb1_tree_connect(smb_client *c, const char *unc, uint8_t kind, uint32_t *tree)
{
    uint8_t *w = begin(c, TREE_CONNECT, 0, 4);
    uint8_t *b = header_of(c) + bytes_at(4);

    w[0] = NO_ANDX;
    put16(w + 6, 1);  // The password: one empty byte, as the session logged on.

    // The path, Unicode from an even place past the password, then the service, in ASCII: any.
    size_t n = smb_utf16(unc, b + 1, SMB_PATH_MAX * 2);

    if(!n) return SMB_STATUS_OBJECT_NAME_INVALID;

    b[1 + n] = b[2 + n] = 0;
    base_memcpy(b + 3 + n, "?????", 6);

    smb_status status = transact(c, 4, 9 + n);

    if(status != SMB_STATUS_SUCCESS) return status;

    const uint8_t *service = bytes_of(c);
    size_t         count   = byte_count(c);

    if(!holds(c, bytes_at(word_count(c)), count) || count < 3) return failed(c);

    // The service: "A:" for a disk, "IPC" for named pipes, "LPT1:" for a printer.
    uint8_t is = service[0] == 'I' && service[1] == 'P' && service[2] == 'C'   ? SMB_TREE_PIPE
                 : service[0] == 'A' && service[1] == ':'                      ? SMB_TREE_DISK
                 : service[0] == 'L' && service[1] == 'P' && service[2] == 'T' ? SMB_TREE_PRINT
                                                                               : 0;

    if(is != kind)
    {
        smb1_tree_disconnect(c, get16(header_of(c) + 24));
        return SMB_STATUS_BAD_NETWORK_NAME;
    }

    *tree = get16(header_of(c) + 24);
    return SMB_STATUS_SUCCESS;
}

void smb1_tree_disconnect(smb_client *c, uint32_t tree)
{
    begin(c, TREE_DISCONNECT, tree, 0);
    transact(c, 0, 0);
}

/** Remembers an open file's path, in a free place or the oldest's: a file opened long ago may be forgotten. */
static void keep_path(smb_client *c, uint16_t fid, const char *path)
{
    smb1_path *place = &c->paths[0];

    for(int i = 0; i < SMB1_PATHS; i++)
    {
        smb1_path *p = &c->paths[i];

        if(p->used && p->fid == fid)
        {
            place = p;
            break;
        }

        if(!p->used && place->used)
            place = p;
        else if(p->used && place->used && p->age < place->age)
            place = p;
    }

    while(*path == '\\' || *path == '/') path++;

    place->used = true;
    place->fid  = fid;
    place->age  = ++c->path_age;
    base_strlcpy(place->path, path, sizeof(place->path));
}

static smb1_path *path_of(smb_client *c, uint16_t fid)
{
    for(int i = 0; i < SMB1_PATHS; i++)
        if(c->paths[i].used && c->paths[i].fid == fid) return &c->paths[i];

    return NULL;
}

smb_status smb1_create(smb_client *c, uint32_t tree, const char *path, uint32_t access, uint32_t share,
                       uint32_t attributes, uint32_t disposition, uint32_t options, smb_fid *fid, smb_file_info *info)
{
    uint8_t *w = begin(c, NT_CREATE_ANDX, tree, 24);
    uint8_t *b = header_of(c) + bytes_at(24);

    // The name, Unicode from an even place: one byte of padding.
    size_t n = path16(path, b + 1, SMB_PATH_MAX * 2);

    if(!n) return SMB_STATUS_OBJECT_NAME_INVALID;

    w[0] = NO_ANDX;
    put16(w + 5, (uint16_t)(n - 2));
    put32(w + 15, access);
    put32(w + 27, attributes);
    put32(w + 31, share);
    put32(w + 35, disposition);
    put32(w + 39, options);
    put32(w + 43, 2);  // Impersonation.

    smb_status status = transact(c, 24, 1 + n);

    if(status != SMB_STATUS_SUCCESS) return status;

    const uint8_t *r = words_of(c);

    // 34 words, or 42 in the extended answer some servers give.
    if(word_count(c) < 34) return failed(c);

    uint16_t handle = get16(r + 5);

    fid->persistent = 0;
    fid->volatile_  = handle;

    if(info)
    {
        base_memset(info, 0, sizeof(*info));
        info->created    = get64(r + 11);
        info->accessed   = get64(r + 19);
        info->written    = get64(r + 27);
        info->changed    = get64(r + 35);
        info->attributes = get32(r + 43);
        info->size       = get64(r + 55);
    }

    keep_path(c, handle, path);

    return SMB_STATUS_SUCCESS;
}

#define LOCKING_LARGE_FILES 0x10  ///< LOCKING_ANDX's ranges have 64-bit offsets and lengths.

smb_status smb1_lock(smb_client *c, uint32_t tree, smb_fid fid, uint64_t start, uint64_t length, bool lock)
{
    bool large = (c->capabilities & CAP_LARGE_FILES) != 0;

    // Without large files, offsets and lengths have 32 bits.
    if(!large && (start > UINT32_MAX || length > UINT32_MAX - start)) return SMB_STATUS_INVALID_PARAMETER;

    uint8_t *w = begin(c, LOCKING_ANDX, tree, 8);
    uint8_t *b = header_of(c) + bytes_at(8);

    w[0] = NO_ANDX;
    put16(w + 4, (uint16_t)fid.volatile_);
    w[6] = large ? LOCKING_LARGE_FILES : 0;
    put32(w + 8, 0);  // A timeout of 0: DOS's locks do not wait.
    put16(w + 12, lock ? 0 : 1);
    put16(w + 14, lock ? 1 : 0);

    // The range, with the PID the header gives.
    put16(b, PID);

    if(large)
    {
        put16(b + 2, 0);
        put32(b + 4, (uint32_t)(start >> 32));
        put32(b + 8, (uint32_t)start);
        put32(b + 12, (uint32_t)(length >> 32));
        put32(b + 16, (uint32_t)length);
    }
    else
    {
        put32(b + 2, (uint32_t)start);
        put32(b + 6, (uint32_t)length);
    }

    return transact(c, 8, large ? 20 : 10);
}

smb_status smb1_close(smb_client *c, uint32_t tree, smb_fid fid)
{
    smb1_path *p = path_of(c, (uint16_t)fid.volatile_);

    if(p) p->used = false;

    uint8_t *w = begin(c, CLOSE, tree, 3);

    put16(w, (uint16_t)fid.volatile_);
    put32(w + 2, 0xFFFFFFFF);  // The server keeps its own time of last writing.
    return transact(c, 3, 0);
}

smb_status smb1_read(smb_client *c, uint32_t tree, smb_fid fid, uint64_t offset, void *buffer, size_t length,
                     size_t *done)
{
    *done = 0;

    if(length > c->max_read) length = c->max_read;

    if(length > SMB_MAX_IO) length = SMB_MAX_IO;

    uint8_t *w = begin(c, READ_ANDX, tree, 12);

    w[0] = NO_ANDX;
    put16(w + 4, (uint16_t)fid.volatile_);
    put32(w + 6, (uint32_t)offset);
    put16(w + 10, (uint16_t)length);
    put32(w + 14, (uint32_t)(length >> 16));  // MaxCountHigh, in the timeout's place.
    put32(w + 20, (uint32_t)(offset >> 32));

    smb_status status = transact(c, 12, 0);

    if(status == SMB_STATUS_END_OF_FILE) return SMB_STATUS_SUCCESS;

    if(status != SMB_STATUS_SUCCESS) return status;

    const uint8_t *r = words_of(c);

    if(word_count(c) != 12) return failed(c);

    size_t count = get16(r + 10) | (size_t)get16(r + 14) << 16, at = get16(r + 12);

    if(count > length || !holds(c, at, count)) return failed(c);

    base_memcpy(buffer, header_of(c) + at, count);
    *done = count;
    return SMB_STATUS_SUCCESS;
}

smb_status smb1_write(smb_client *c, uint32_t tree, smb_fid fid, uint64_t offset, const void *buffer, size_t length,
                      size_t *done)
{
    *done = 0;

    if(length > c->max_write) length = c->max_write;

    uint8_t *w  = begin(c, WRITE_ANDX, tree, 14);
    size_t   at = bytes_at(14) + 1;  // The data from an even place.

    w[0] = NO_ANDX;
    put16(w + 4, (uint16_t)fid.volatile_);
    put32(w + 6, (uint32_t)offset);
    put16(w + 18, (uint16_t)(length >> 16));
    put16(w + 20, (uint16_t)length);
    put16(w + 22, (uint16_t)at);
    put32(w + 24, (uint32_t)(offset >> 32));
    base_memcpy(header_of(c) + at, buffer, length);

    smb_status status = transact(c, 14, 1 + length);

    if(status != SMB_STATUS_SUCCESS) return status;

    const uint8_t *r = words_of(c);

    if(word_count(c) != 6) return failed(c);

    *done = get16(r + 4) | (size_t)get16(r + 8) << 16;

    if(*done > length) *done = length;

    return SMB_STATUS_SUCCESS;
}

smb_status smb1_flush(smb_client *c, uint32_t tree, smb_fid fid)
{
    uint8_t *w = begin(c, FLUSH, tree, 1);

    put16(w, (uint16_t)fid.volatile_);
    return transact(c, 1, 0);
}

/**
 * A TRANS2 request: @p setup's subcommand, with @p parameters and @p data. Its answer's parameters and data are
 * found in c->buffer through @p out_parameters and @p out_data, which must come in one message.
 */
static smb_status trans2(smb_client *c, uint32_t tree, uint16_t setup, const uint8_t *parameters,
                         size_t parameter_count, const uint8_t *data, size_t data_count, uint16_t max_data,
                         const uint8_t **out_parameters, size_t *out_parameter_count, const uint8_t **out_data,
                         size_t *out_data_count)
{
    uint8_t *w = begin(c, TRANSACTION2, tree, 15);
    uint8_t *h = header_of(c);

    // The empty name, then the parameters and the data each from a 4-byte boundary.
    size_t name_at       = bytes_at(15);
    size_t parameters_at = (name_at + 1 + 3) & ~(size_t)3;
    size_t data_at       = (parameters_at + parameter_count + 3) & ~(size_t)3;

    if(data_at + data_count > sizeof(c->buffer) - NETBIOS) return SMB_STATUS_INVALID_PARAMETER;

    put16(w, (uint16_t)parameter_count);
    put16(w + 2, (uint16_t)data_count);
    put16(w + 4, 64);
    put16(w + 6, max_data);
    put16(w + 18, (uint16_t)parameter_count);
    put16(w + 20, (uint16_t)parameters_at);
    put16(w + 22, (uint16_t)data_count);
    put16(w + 24, (uint16_t)(data_count ? data_at : 0));
    w[26] = 1;
    put16(w + 28, setup);
    base_memset(h + name_at, 0, data_at - name_at);
    base_memcpy(h + parameters_at, parameters, parameter_count);

    if(data_count) base_memcpy(h + data_at, data, data_count);

    smb_status status = transact(c, 15, data_at + data_count - name_at);

    if(status != SMB_STATUS_SUCCESS && status != 0x80000005u) return status;

    const uint8_t *r = words_of(c);

    if(word_count(c) < 10) return failed(c);

    size_t parameter_length = get16(r + 6), parameter_offset = get16(r + 8);
    size_t data_length = get16(r + 12), data_offset = get16(r + 14);

    // An answer in several messages is more than was asked for.
    if(get16(r) != parameter_length || get16(r + 2) != data_length || !holds(c, parameter_offset, parameter_length) ||
       !holds(c, data_offset, data_length))
        return failed(c);

    *out_parameters      = h + parameter_offset;
    *out_parameter_count = parameter_length;
    *out_data            = h + data_offset;
    *out_data_count      = data_length;
    return status;
}

static void find_close(smb_client *c, uint32_t tree, uint16_t sid)
{
    uint8_t *w = begin(c, FIND_CLOSE2, tree, 1);

    put16(w, sid);
    transact(c, 1, 0);
}

smb_status smb1_list(smb_client *c, uint32_t tree, smb_fid fid, const char *pattern, smb_entry_visitor visit,
                     void *context)
{
    const smb1_path *directory = path_of(c, (uint16_t)fid.volatile_);

    if(!directory) return SMB_STATUS_INVALID_PARAMETER;

    // The search is by name: the directory's path, then the pattern.
    char   search[SMB_PATH_MAX];
    size_t n = base_strlcpy(search, directory->path, sizeof(search));

    if(n && n + 1 < sizeof(search)) search[n++] = '\\';

    search[n] = '\0';
    base_strlcat(search, pattern, sizeof(search));

    uint8_t  parameters[12 + SMB_PATH_MAX * 2];
    uint16_t sid                = 0;
    bool     ends               = false;
    char     last[SMB_NAME_MAX] = "";

    for(bool first = true; !ends; first = false)
    {
        size_t count;

        if(first)
        {
            put16(parameters, 0x0016);  // Hidden, system and directories too.
            put16(parameters + 2, 1024);
            put16(parameters + 4, FIND_CLOSE_AT_EOS);
            put16(parameters + 6, FIND_BOTH_DIRECTORY);
            put32(parameters + 8, 0);
            count = path16(search, parameters + 12, sizeof(parameters) - 12);
        }
        else
        {
            put16(parameters, sid);
            put16(parameters + 2, 1024);
            put16(parameters + 4, FIND_BOTH_DIRECTORY);
            put32(parameters + 6, 0);
            put16(parameters + 10, FIND_CONTINUE | FIND_CLOSE_AT_EOS);
            count                  = smb_utf16(last, parameters + 12, sizeof(parameters) - 14);
            parameters[12 + count] = parameters[13 + count] = 0;
            count += 2;
        }

        if(!count) return SMB_STATUS_OBJECT_NAME_INVALID;

        const uint8_t *p, *d;
        size_t         p_length, d_length;
        smb_status     status = trans2(c, tree, first ? FIND_FIRST2 : FIND_NEXT2, parameters, 12 + count, NULL, 0,
                                       TRANS_DATA, &p, &p_length, &d, &d_length);

        // Nothing matches.
        if(first && (status == SMB_STATUS_NO_SUCH_FILE || status == SMB_STATUS_NO_MORE_FILES))
            return SMB_STATUS_SUCCESS;

        if(!first && status == SMB_STATUS_NO_MORE_FILES) return SMB_STATUS_SUCCESS;

        if(status != SMB_STATUS_SUCCESS) return status;

        if(p_length < (first ? 10u : 8u)) return failed(c);

        if(first) sid = get16(p);

        uint16_t entries = get16(p + (first ? 2 : 0));

        ends = get16(p + (first ? 4 : 2)) != 0;

        const uint8_t *e = d, *end = d + d_length;

        // SMB_FIND_FILE_BOTH_DIRECTORY_INFO entries, chained by NextEntryOffset, as SMB2's are.
        for(uint16_t i = 0; i < entries; i++)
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

            // Some servers count the name's terminator.
            while(name_length >= 2 && !e[94 + name_length - 2] && !e[94 + name_length - 1]) name_length -= 2;

            if(!smb_utf8(e + 94, name_length, info.name, sizeof(info.name)) ||
               !smb_utf8(e + 70, e[68] <= 24 ? e[68] : 24, info.short_name, sizeof(info.short_name)))
                return failed(c);

            base_strlcpy(last, info.name, sizeof(last));

            if(!visit(context, &info))
            {
                if(!ends) find_close(c, tree, sid);

                return SMB_STATUS_SUCCESS;
            }

            if(next == 0 || (size_t)(end - e) <= next) break;

            e += next;
        }

        if(entries == 0) break;
    }

    return SMB_STATUS_SUCCESS;
}

smb_status smb1_query(smb_client *c, uint32_t tree, smb_fid fid, smb_file_info *info)
{
    uint8_t        parameters[4];
    const uint8_t *p, *d;
    size_t         p_length, d_length;

    put16(parameters, (uint16_t)fid.volatile_);
    put16(parameters + 2, QUERY_FILE_ALL);

    smb_status status = trans2(c, tree, QUERY_FILE_INFORMATION, parameters, sizeof(parameters), NULL, 0, 4096, &p,
                               &p_length, &d, &d_length);

    if(status != SMB_STATUS_SUCCESS && status != 0x80000005u) return status;

    if(d_length < 56) return failed(c);

    base_memset(info, 0, sizeof(*info));
    info->created    = get64(d);
    info->accessed   = get64(d + 8);
    info->written    = get64(d + 16);
    info->changed    = get64(d + 24);
    info->attributes = get32(d + 32);
    info->size       = get64(d + 48);
    return SMB_STATUS_SUCCESS;
}

static smb_status set_info(smb_client *c, uint32_t tree, smb_fid fid, uint16_t level, const uint8_t *data,
                           size_t length)
{
    uint8_t        parameters[6] = {0};
    const uint8_t *p, *d;
    size_t         p_length, d_length;

    put16(parameters, (uint16_t)fid.volatile_);
    put16(parameters + 2, level);
    return trans2(c, tree, SET_FILE_INFORMATION, parameters, sizeof(parameters), data, length, 0, &p, &p_length, &d,
                  &d_length);
}

smb_status smb1_set_basic(smb_client *c, uint32_t tree, smb_fid fid, uint64_t created, uint64_t accessed,
                          uint64_t written, uint32_t attributes)
{
    uint8_t d[40] = {0};

    put64(d, created);
    put64(d + 8, accessed);
    put64(d + 16, written);
    put32(d + 32, attributes);
    return set_info(c, tree, fid, SET_FILE_BASIC, d, sizeof(d));
}

smb_status smb1_set_size(smb_client *c, uint32_t tree, smb_fid fid, uint64_t size)
{
    uint8_t d[8];

    put64(d, size);
    return set_info(c, tree, fid, SET_FILE_END_OF_FILE, d, sizeof(d));
}

/** The length of @p path's directory part, without the separator: 0 for the share's root. */
static size_t directory_length(const char *path)
{
    size_t length = 0;

    for(size_t i = 0; path[i]; i++)
        if(path[i] == '\\' || path[i] == '/') length = i;

    return length;
}

/** SMB1's RENAME, by names: @p from to @p to, both from the share's root. */
static smb_status rename_by_names(smb_client *c, uint32_t tree, const char *from, const char *to)
{
    uint8_t *w = begin(c, RENAME, tree, 1);
    uint8_t *b = header_of(c) + bytes_at(1);

    put16(w, 0x0016);  // Hidden, system and directories too.

    // Each name follows a buffer format byte, Unicode from an even place: the second has a byte of padding.
    b[0]     = 0x04;
    size_t n = path16(from, b + 1, SMB_PATH_MAX * 2);

    if(!n) return SMB_STATUS_OBJECT_NAME_INVALID;

    b[1 + n] = 0x04;
    b[2 + n] = 0;

    size_t m = path16(to, b + 3 + n, SMB_PATH_MAX * 2);

    if(!m) return SMB_STATUS_OBJECT_NAME_INVALID;

    return transact(c, 1, 3 + n + m);
}

smb_status smb1_rename(smb_client *c, uint32_t tree, smb_fid fid, const char *path, bool replace)
{
    const smb1_path *old = path_of(c, (uint16_t)fid.volatile_);

    while(*path == '\\' || *path == '/') path++;

    if(!old) return SMB_STATUS_INVALID_PARAMETER;

    size_t from = directory_length(old->path), to = directory_length(path);

    // Into another directory: by names, which servers take for an open file shared for deleting.
    if(from != to || base_strncasecmp(old->path, path, from))
    {
        char source[SMB_PATH_MAX];

        base_strlcpy(source, old->path, sizeof(source));
        return rename_by_names(c, tree, source, path);
    }

    if(!(c->capabilities & CAP_INFOLEVEL_PASSTHRU)) return SMB_STATUS_NOT_SUPPORTED;

    // Within its directory: FILE_RENAME_INFORMATION passed through, with the new name alone.
    const char *name                     = path + (to ? to + 1 : 0);
    uint8_t     d[12 + SMB_NAME_MAX * 2] = {0};
    size_t      n                        = smb_utf16(name, d + 12, sizeof(d) - 12);

    if(!n) return SMB_STATUS_OBJECT_NAME_INVALID;

    d[0] = replace ? 1 : 0;
    put32(d + 8, (uint32_t)n);
    return set_info(c, tree, fid, SET_FILE_RENAME, d, 12 + n);
}

smb_status smb1_set_delete(smb_client *c, uint32_t tree, smb_fid fid)
{
    const uint8_t d[1] = {1};

    return set_info(c, tree, fid, SET_FILE_DISPOSITION, d, sizeof(d));
}

/** A QUERY_FS_INFORMATION of @p level: its data, at least @p want bytes, through @p data. */
static smb_status fs_query(smb_client *c, uint32_t tree, uint16_t level, size_t want, const uint8_t **data,
                           size_t *length)
{
    uint8_t        parameters[2];
    const uint8_t *p;
    size_t         p_length;

    put16(parameters, level);

    smb_status status = trans2(c, tree, QUERY_FS_INFORMATION, parameters, sizeof(parameters), NULL, 0, 1024, &p,
                               &p_length, data, length);

    if(status == 0x80000005u) status = SMB_STATUS_SUCCESS;

    if(status == SMB_STATUS_SUCCESS && *length < want) return failed(c);

    return status;
}

smb_status smb1_fs_query(smb_client *c, uint32_t tree, smb_fs_info *info)
{
    const uint8_t *d;
    size_t         length;

    base_memset(info, 0, sizeof(*info));

    smb_status status = fs_query(c, tree, QUERY_FS_SIZE, 24, &d, &length);

    if(status != SMB_STATUS_SUCCESS) return status;

    info->total_units      = get64(d);
    info->free_units       = get64(d + 8);
    info->sectors_per_unit = get32(d + 16);
    info->bytes_per_sector = get32(d + 20);

    // The label is a nicety: a server without it still serves.
    if(fs_query(c, tree, QUERY_FS_VOLUME, 18, &d, &length) == SMB_STATUS_SUCCESS)
    {
        uint32_t label = get32(d + 12);

        info->serial = get32(d + 8);

        if(label <= 128 && 18 + label <= length) smb_utf8(d + 18, label, info->label, sizeof(info->label));
    }

    return SMB_STATUS_SUCCESS;
}