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
 * @brief SERVER.EXE's SMB2 and SMB3 protocol (MS-SMB2): from NEGOTIATE to the file operations.
 *
 * A frame holds one message or several chained (compounded), each answered in a frame of their own with the answers
 * chained the same way. Dialects 2.0.2 to 3.1.1 are offered, with 3.1.1's pre-authentication integrity; signing is
 * required once logged on, with HMAC-SHA256 (2.x) or AES-128-CMAC (3.x), and every answer of a session is signed.
 * SMB 3 encrypts with AES-128-CCM (3.0, 3.0.2) or AES-128-GCM (3.1.1, when offered): an encrypted request is answered
 * encrypted, and the sessions and shares SERVER.INI says must be encrypted refuse what comes unencrypted.
 * SMB1's NEGOTIATE is answered only to move a client to SMB2, with the "SMB 2.???" wildcard. Files are DOS64's, through
 * its system calls: a share is a directory, its files and directories open as clients ask, read, written, listed,
 * renamed and deleted; DOS attributes and times map to Windows'. A client's share access becomes DOS64's sharing mode
 * and LOCK takes DOS64's record locks, each open their owner, so clients, DOS64's programs and the VDM's see each
 * other's (D264). Change notifications and oplocks are not offered. IPC$ has one pipe, srvsvc, which lists the shares
 * (rpc.c).
 */

#include <dos64/dos64.h>
#include <smb/crypto.h>
#include <smb/ntlm.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "server.h"

#define HEADER 64

/// Header fields.
#define H_COMMAND   12
#define H_CREDITS   14
#define H_FLAGS     16
#define H_NEXT      20
#define H_MESSAGE   24
#define H_TREE      36
#define H_SESSION   40
#define H_SIGNATURE 48

#define CREDITS_MAX 64

#define FSCTL_DFS_GET_REFERRALS       0x00060194u
#define FSCTL_VALIDATE_NEGOTIATE_INFO 0x00140204u
#define FSCTL_PIPE_TRANSCEIVE         0x0011C017u
#define PIPE_OUT_MAX                  32768  ///< What a pipe's answer may hold.
#define QUERY_RESTART_SCANS           0x01
#define QUERY_RETURN_SINGLE_ENTRY     0x02
#define QUERY_REOPEN                  0x10
#define CLOSE_POSTQUERY_ATTRIB        0x0001
#define FILE_DEVICE_DISK              0x00000007u
#define FS_CASE_PRESERVED_NAMES       0x00000002u
#define FS_UNICODE_ON_DISK            0x00000004u
#define READ_EOF_STATUS               SMB_STATUS_END_OF_FILE

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }

static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p + 4) << 32; }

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

/** One request being answered. */
typedef struct
{
    server_connection *c;
    const uint8_t     *request;  ///< Its header, then its body.
    size_t             length;
    server_session    *session;
    server_tree       *tree;
    uint8_t           *body;  ///< Where the answer's body goes.
    size_t             room;
    uint64_t           related_file;  ///< The FileId a related CREATE gave.
    server_session    *ended;         ///< A session LOGOFF ended: forgotten once its answer is signed or sealed.
} call;

/// Sessions, trees and open files.

static server_session *session_of(server_connection *c, uint64_t id)
{
    for(int i = 0; i < SERVER_SESSIONS; i++)
        if(id && c->sessions[i].id == id) return &c->sessions[i];

    return NULL;
}

static server_tree *tree_of(server_session *s, uint32_t id)
{
    for(int i = 0; s && i < SERVER_TREES; i++)
        if(id && s->trees[i].id == id) return &s->trees[i];

    return NULL;
}

static void close_open(server_open *o)
{
    if(!o->id) return;

    if(o->handle >= 0) dos64_close(o->handle);

    if(o->search >= 0) dos64_find_close(o->search);

    if(o->delete_on_close) o->directory ? dos64_rmdir(o->path) : dos64_delete(o->path);

    free(o->pipe_out);
    memset(o, 0, sizeof(*o));
    o->handle = o->search = -1;
}

/** Closes the files a session or a tree opened: all of the session's when @p tree is 0. */
static void close_opens(server_connection *c, uint64_t session, uint32_t tree)
{
    for(int i = 0; i < SERVER_OPENS; i++)
        if(c->opens[i].id && c->opens[i].session == session && (!tree || c->opens[i].tree == tree))
            close_open(&c->opens[i]);
}

void server_share_removed(int index)
{
    for(int i = 0; i < SERVER_CONNECTIONS; i++)
        for(int s = 0; s < SERVER_SESSIONS; s++)
            for(int t = 0; t < SERVER_TREES; t++)
            {
                server_connection *c    = &server.connections[i];
                server_tree       *tree = &c->sessions[s].trees[t];

                if(!tree->id) continue;

                // A tree of the share answers NETWORK_NAME_DELETED from now on.
                if(tree->share == index)
                {
                    close_opens(c, c->sessions[s].id, tree->id);
                    memset(tree, 0, sizeof(*tree));
                }
                else if(tree->share > index)
                    tree->share--;
            }
}

void server_user_removed(const char *name)
{
    for(int i = 0; i < SERVER_CONNECTIONS; i++)
        for(int s = 0; s < SERVER_SESSIONS; s++)
        {
            server_connection *c       = &server.connections[i];
            server_session    *session = &c->sessions[s];

            // Its requests answer USER_SESSION_DELETED from now on.
            if(session->id && session->valid && !dos64_stricmp(session->auth.user, name))
            {
                close_opens(c, session->id, 0);
                memset(session, 0, sizeof(*session));
            }
        }
}

void server_connection_reset(server_connection *c)
{
    for(int i = 0; i < SERVER_OPENS; i++) close_open(&c->opens[i]);

    memset(c->sessions, 0, sizeof(c->sessions));
    c->dialect      = 0;
    c->broken       = false;
    c->cipher       = 0;
    c->capabilities = 0;
    c->in_length = c->out_length = c->out_sent = 0;
}

static server_open *open_of(call *x, uint64_t id)
{
    // A related request's FileId of all ones is the previous CREATE's.
    if(id == UINT64_MAX) id = x->related_file;

    for(int i = 0; i < SERVER_OPENS; i++)
    {
        server_open *o = &x->c->opens[i];

        if(id && o->id == id && x->session && o->session == x->session->id) return o;
    }

    return NULL;
}

/// Names: SMB2 writes UTF-16LE, DOS64 takes UTF-8.

static bool name_of(const uint8_t *request, size_t length, size_t offset, size_t size, char *out, size_t out_size)
{
    if(!size)
    {
        out[0] = '\0';
        return true;
    }

    if(offset > length || size > length - offset) return false;

    return smb_utf8(request + offset, size, out, out_size);
}

/** Writes @p name as UTF-16LE at @p out: its bytes. */
static size_t utf16(const char *name, uint8_t *out, size_t size) { return smb_utf16(name, out, size); }

/// Statuses.

/// The critical error the server's handler last failed: what a call that returns FAIL_ON_CRITICAL met.
static uint16_t critical_error;

static int fail_critical(const dos64_critical_error *e)
{
    critical_error = e->error;
    return DOS64_CRITICAL_FAIL;
}

void server_fail_critical_errors(void) { dos64_set_handler(DOS64_HANDLER_CRITICAL_ERROR, (void *)fail_critical); }

static uint32_t status_of(int64_t error)
{
    switch(error < 0 ? -error : error)
    {
        case DOS64_E_FAIL_ON_CRITICAL:
            return critical_error && critical_error != DOS64_E_FAIL_ON_CRITICAL ? status_of(critical_error)
                                                                                : SMB_STATUS_NO_SUCH_DEVICE;
        case DOS64_E_FILE_NOT_FOUND:
            return SMB_STATUS_OBJECT_NAME_NOT_FOUND;
        case DOS64_E_PATH_NOT_FOUND:
            return SMB_STATUS_OBJECT_PATH_NOT_FOUND;
        case DOS64_E_ACCESS_DENIED:
            return SMB_STATUS_ACCESS_DENIED;
        case DOS64_E_FILE_EXISTS:
            return SMB_STATUS_OBJECT_NAME_COLLISION;
        case DOS64_E_DIRECTORY_NOT_EMPTY:
            return SMB_STATUS_DIRECTORY_NOT_EMPTY;
        case DOS64_E_DISK_FULL:
            return SMB_STATUS_DISK_FULL;
        case DOS64_E_WRITE_PROTECT:
            return SMB_STATUS_MEDIA_WRITE_PROTECTED;
        case DOS64_E_SHARING_VIOLATION:
            return SMB_STATUS_SHARING_VIOLATION;
        case DOS64_E_LOCK_VIOLATION:
            return SMB_STATUS_FILE_LOCK_CONFLICT;
        case DOS64_E_SHARING_BUFFER_FULL:
            return SMB_STATUS_INSUFFICIENT_RESOURCES;
        case DOS64_E_INVALID_NAME:
            return SMB_STATUS_OBJECT_NAME_INVALID;
        case DOS64_E_NOT_READY:
        case DOS64_E_INVALID_DRIVE:
            return SMB_STATUS_NO_SUCH_DEVICE;
        default:
            return SMB_STATUS_ACCESS_DENIED;
    }
}

/// NEGOTIATE.

static const uint16_t dialects[] = {SMB2_DIALECT_311, SMB2_DIALECT_302, SMB2_DIALECT_300, SMB2_DIALECT_210,
                                    SMB2_DIALECT_202};

/** Writes NEGOTIATE's answer for @p dialect: its body's length. */
static size_t negotiate_answer(call *x, uint16_t dialect, bool with_contexts)
{
    uint8_t *b = x->body;
    size_t   hint;

    memset(b, 0, 64);
    put16(b, 65);
    put16(b + 2, SMB2_SIGNING_ENABLED | SMB2_SIGNING_REQUIRED);
    put16(b + 4, dialect);
    memcpy(b + 8, server.guid, 16);
    put32(b + 24, x->c->capabilities);
    put32(b + 28, SERVER_IO_MAX);
    put32(b + 32, SERVER_IO_MAX);
    put32(b + 36, SERVER_IO_MAX);
    put64(b + 40, files_now());
    put64(b + 48, server.start_time);
    hint = auth_hint(b + 64, x->room - 64);
    put16(b + 56, HEADER + 64);
    put16(b + 58, (uint16_t)hint);

    size_t n = 64 + hint;

    if(!with_contexts) return n;

    // SMB 3.1.1: the pre-authentication integrity context, SHA-512 with a salt of its own, 8-aligned.
    while((HEADER + n) % 8) b[n++] = 0;

    uint8_t *context = b + n;

    put32(b + 60, (uint32_t)(HEADER + n));
    put16(b + 6, 1);
    put16(context, SMB2_PREAUTH_INTEGRITY_CAPABILITIES);
    put16(context + 2, 38);
    put32(context + 4, 0);
    put16(context + 8, 1);
    put16(context + 10, 32);
    put16(context + 12, SMB2_PREAUTH_SHA512);
    server_random(context + 14, 32);
    n += 8 + 38;

    // And the cipher chosen, when the client offered one the server has.
    if(!x->c->cipher) return n;

    while((HEADER + n) % 8) b[n++] = 0;

    context = b + n;
    put16(b + 6, 2);
    put16(context, SMB2_ENCRYPTION_CAPABILITIES);
    put16(context + 2, 4);
    put32(context + 4, 0);
    put16(context + 8, 1);
    put16(context + 10, x->c->cipher);
    return n + 8 + 4;
}

static uint32_t negotiate(call *x, size_t *length)
{
    const uint8_t     *r = x->request + HEADER;
    server_connection *c = x->c;

    if(x->length < HEADER + 36 || c->dialect) return SMB_STATUS_INVALID_PARAMETER;

    unsigned count = get16(r + 2);

    if(!count || x->length < HEADER + 36 + 2 * (size_t)count) return SMB_STATUS_INVALID_PARAMETER;

    c->client_security     = get16(r + 4);
    c->client_capabilities = get32(r + 8);
    memcpy(c->client_guid, r + 12, 16);
    c->client_dialect_count = 0;

    uint16_t chosen = 0;

    for(size_t d = 0; d < sizeof(dialects) / sizeof(dialects[0]) && !chosen; d++)
        for(unsigned i = 0; i < count; i++)
            if(get16(r + 36 + 2 * i) == dialects[d]) chosen = dialects[d];

    for(unsigned i = 0; i < count && i < 16; i++) c->client_dialects[c->client_dialect_count++] = get16(r + 36 + 2 * i);

    if(!chosen) return SMB_STATUS_NOT_SUPPORTED;

    // 3.1.1 needs the client's pre-authentication integrity context, with SHA-512.
    if(chosen == SMB2_DIALECT_311)
    {
        uint32_t offset   = get32(r + 28);
        unsigned contexts = get16(r + 32);
        bool     sha512 = false, gcm = false, ccm = false;

        for(size_t at = offset; contexts-- && at + 8 <= x->length;)
        {
            const uint8_t *p    = x->request + at;
            uint16_t       type = get16(p), size = get16(p + 2);

            if(at + 8 + size > x->length) break;

            if(type == SMB2_PREAUTH_INTEGRITY_CAPABILITIES && size >= 4)
                for(unsigned i = 0; i < get16(p + 8) && 12 + 2 * (size_t)i + 2 <= 8 + (size_t)size; i++)
                    if(get16(p + 12 + 2 * i) == SMB2_PREAUTH_SHA512) sha512 = true;

            if(type == SMB2_ENCRYPTION_CAPABILITIES && size >= 2)
                for(unsigned i = 0; i < get16(p + 8) && 10 + 2 * (size_t)i + 2 <= 8 + (size_t)size; i++)
                {
                    gcm |= get16(p + 10 + 2 * i) == SMB2_CIPHER_AES128_GCM;
                    ccm |= get16(p + 10 + 2 * i) == SMB2_CIPHER_AES128_CCM;
                }

            at = (at + 8 + size + 7) & ~(size_t)7;
        }

        if(!sha512) return SMB_STATUS_INVALID_PARAMETER;

        // GCM is faster and was made for 3.1.1; CCM is what 3.0 had.
        c->cipher = gcm ? SMB2_CIPHER_AES128_GCM : ccm ? SMB2_CIPHER_AES128_CCM : 0;

        memset(c->preauth, 0, sizeof(c->preauth));
        smb_preauth_update(c->preauth, x->request, x->length);
    }

    // 3.0 and 3.0.2 encrypt with AES-128-CCM when both ends can.
    if((chosen == SMB2_DIALECT_300 || chosen == SMB2_DIALECT_302) && (c->client_capabilities & SMB2_CAP_ENCRYPTION))
    {
        c->cipher       = SMB2_CIPHER_AES128_CCM;
        c->capabilities = SMB2_CAP_ENCRYPTION;
    }

    c->dialect = chosen;
    *length    = negotiate_answer(x, chosen, chosen == SMB2_DIALECT_311);
    return SMB_STATUS_SUCCESS;
}

/// SESSION_SETUP and LOGOFF.

static bool find_account(void *context, const char *user, uint8_t hash[16])
{
    (void)context;

    const server_account *a = server_config_account(&server.config, user);

    if(a) memcpy(hash, a->hash, 16);

    return a != NULL;
}

/** Derives the session's signing key, as the dialect wants it (MS-SMB2 3.3.5.5.3). */
static void session_keys(server_connection *c, server_session *s)
{
    static const char label30[] = "SMB2AESCMAC", context30[] = "SmbSign", label311[] = "SMBSigningKey";
    static const char cipher30[] = "SMB2AESCCM", in30[] = "ServerIn ", out30[] = "ServerOut";
    static const char in311[] = "SMBC2SCipherKey", out311[] = "SMBS2CCipherKey";
    const char       *preauth = (const char *)s->preauth;

    // The client encrypts with what the server decrypts with: ServerIn, and the other way round.
    if(c->cipher && c->dialect == SMB2_DIALECT_311)
    {
        smb_kdf(s->auth.session_key, in311, sizeof(in311), preauth, sizeof(s->preauth), s->decryption_key);
        smb_kdf(s->auth.session_key, out311, sizeof(out311), preauth, sizeof(s->preauth), s->encryption_key);
    }
    else if(c->cipher)
    {
        smb_kdf(s->auth.session_key, cipher30, sizeof(cipher30), in30, sizeof(in30), s->decryption_key);
        smb_kdf(s->auth.session_key, cipher30, sizeof(cipher30), out30, sizeof(out30), s->encryption_key);
    }

    if(c->dialect == SMB2_DIALECT_311)
        smb_kdf(s->auth.session_key, label311, sizeof(label311), (const char *)s->preauth, sizeof(s->preauth),
                s->signing_key);
    else if(c->dialect >= SMB2_DIALECT_300)
        smb_kdf(s->auth.session_key, label30, sizeof(label30), context30, sizeof(context30), s->signing_key);
    else
        memcpy(s->signing_key, s->auth.session_key, 16);
}

static uint32_t session_setup(call *x, size_t *length, server_session **signer)
{
    const uint8_t     *r = x->request + HEADER;
    server_connection *c = x->c;

    if(x->length < HEADER + 25 || !c->dialect) return SMB_STATUS_INVALID_PARAMETER;

    size_t token_offset = get16(r + 12), token_length = get16(r + 14);

    if(token_offset > x->length || token_length > x->length - token_offset) return SMB_STATUS_INVALID_PARAMETER;

    const uint8_t  *token = x->request + token_offset;
    uint64_t        id    = get64(x->request + H_SESSION);
    server_session *s     = session_of(c, id);
    uint8_t        *b     = x->body;
    size_t          n     = 0;
    uint32_t        status;

    if(!id)
    {
        // A new logon: its session, and its pre-authentication hash from NEGOTIATE's.
        for(int i = 0; i < SERVER_SESSIONS && !s; i++)
            if(!c->sessions[i].id) s = &c->sessions[i];

        if(!s) return SMB_STATUS_REQUEST_NOT_ACCEPTED;

        memset(s, 0, sizeof(*s));
        s->id = ++server.next_id | 0x0000400000000000ULL;
        memcpy(s->preauth, c->preauth, sizeof(s->preauth));

        uint8_t random[8];

        server_random(random, sizeof(random));

        if(c->dialect == SMB2_DIALECT_311) smb_preauth_update(s->preauth, x->request, x->length);

        n = auth_challenge(&s->auth, token, token_length, random, server.config.name, server.config.workgroup,
                           files_now(), b + 8, x->room - 8);

        if(!n)
        {
            memset(s, 0, sizeof(*s));
            return SMB_STATUS_LOGON_FAILURE;
        }

        status = SMB_STATUS_MORE_PROCESSING_REQUIRED;
    }
    else
    {
        if(!s || s->valid) return SMB_STATUS_USER_SESSION_DELETED;

        if(c->dialect == SMB2_DIALECT_311) smb_preauth_update(s->preauth, x->request, x->length);

        size_t written = 0;
        int result = auth_authenticate(&s->auth, token, token_length, find_account, NULL, b + 8, x->room - 8, &written);

        if(result <= 0)
        {
            dos64_log("server", result ? "a malformed logon was refused" : "a logon was refused");
            memset(s, 0, sizeof(*s));
            return SMB_STATUS_LOGON_FAILURE;
        }

        // A server that encrypts everything refuses clients that cannot.
        if(server.config.encrypt && !c->cipher)
        {
            dos64_log("server", "a client that cannot encrypt was refused");
            memset(s, 0, sizeof(*s));
            return SMB_STATUS_ACCESS_DENIED;
        }

        s->valid   = true;
        s->encrypt = server.config.encrypt;
        session_keys(c, s);
        *signer = s;
        n       = written;
        status  = SMB_STATUS_SUCCESS;
    }

    put16(b, 9);
    put16(b + 2, s->encrypt ? SMB2_SESSION_FLAG_ENCRYPT_DATA : 0);
    put16(b + 4, (uint16_t)(HEADER + 8));
    put16(b + 6, (uint16_t)n);
    x->session = s;
    *length    = 8 + n;
    return status;
}

/// TREE_CONNECT and TREE_DISCONNECT.

static uint32_t tree_connect(call *x, size_t *length)
{
    const uint8_t *r = x->request + HEADER;
    char           path[SERVER_PATH_MAX];

    if(!x->session || !x->session->valid) return SMB_STATUS_USER_SESSION_DELETED;

    if(x->length < HEADER + 9 || !name_of(x->request, x->length, get16(r + 4), get16(r + 6), path, sizeof(path)))
        return SMB_STATUS_INVALID_PARAMETER;

    // \\server\share: the share is the last part.
    const char *name = strrchr(path, '\\');

    name = name ? name + 1 : path;

    int share;

    if(!strcmp(name, "IPC$") || !strcmp(name, "ipc$"))
        share = -1;
    else
    {
        const server_share *s = server_config_share(&server.config, name);

        if(!s) return SMB_STATUS_BAD_NETWORK_NAME;

        // A share that must be encrypted refuses clients that cannot.
        if(s->encrypt && !x->c->cipher) return SMB_STATUS_ACCESS_DENIED;

        share = (int)(s - server.config.shares);
    }

    server_tree *t = NULL;

    for(int i = 0; i < SERVER_TREES && !t; i++)
        if(!x->session->trees[i].id) t = &x->session->trees[i];

    if(!t) return SMB_STATUS_REQUEST_NOT_ACCEPTED;

    t->id      = ++x->c->next_tree;
    t->share   = share;
    t->encrypt = share >= 0 && server.config.shares[share].encrypt;
    x->tree    = t;

    uint8_t *b = x->body;

    memset(b, 0, 16);
    put16(b, 16);
    b[2] = share < 0 ? SMB2_SHARE_TYPE_PIPE : SMB2_SHARE_TYPE_DISK;

    // No caching of what clients read: the server offers no oplocks or leases.
    put32(b + 4, (share < 0 ? 0 : 0x00000030u) | (t->encrypt ? SMB2_SHAREFLAG_ENCRYPT_DATA : 0));
    put32(b + 12, 0x001F01FFu);
    *length = 16;
    return SMB_STATUS_SUCCESS;
}

/// CREATE and CLOSE.

/** Writes a file's times, sizes and attributes as CREATE and CLOSE answer them, at @p p. */
static void put_times(uint8_t *p, const files_info *info)
{
    put64(p, info->created);
    put64(p + 8, info->accessed);
    put64(p + 16, info->written);
    put64(p + 24, info->changed);
    put64(p + 32, info->allocation);
    put64(p + 40, info->size);
    put32(p + 48, info->attributes);
}

/** The information of @p path, a share's root when @p root. */
static bool info_of(const char *path, files_info *info)
{
    dos64_file_info f;

    if(dos64_get_info(path, &f) >= 0)
    {
        files_info_of(&f, info);
        return true;
    }

    // A drive's root has no entry of its own: a directory without times.
    size_t n = strlen(path);

    if(n == 3 && path[1] == ':' && path[2] == '\\')
    {
        memset(info, 0, sizeof(*info));
        info->attributes = SMB_ATTR_DIRECTORY;
        return true;
    }

    return false;
}

/** The shares as SRVSVC lists them. */
static rpc_shares shares_of(void)
{
    static const char *names[SERVER_SHARES], *remarks[SERVER_SHARES];

    for(unsigned i = 0; i < server.config.share_count; i++)
    {
        names[i]   = server.config.shares[i].name;
        remarks[i] = server.config.shares[i].remark;
    }

    return (rpc_shares){server.config.name, "", server.config.share_count, names, remarks};
}

static uint32_t open_pipe(call *x, const char *name, size_t *length)
{
    while(*name == '\\') name++;

    if(dos64_stricmp(name, "srvsvc")) return SMB_STATUS_OBJECT_NAME_NOT_FOUND;

    server_open *o = NULL;

    for(int i = 0; i < SERVER_OPENS && !o; i++)
        if(!x->c->opens[i].id) o = &x->c->opens[i];

    if(!o) return SMB_STATUS_REQUEST_NOT_ACCEPTED;

    memset(o, 0, sizeof(*o));
    o->handle = o->search = -1;
    o->pipe_out           = malloc(PIPE_OUT_MAX);

    if(!o->pipe_out) return SMB_STATUS_REQUEST_NOT_ACCEPTED;

    o->pipe     = true;
    o->writable = true;
    o->id       = ++server.next_id;
    o->session  = x->session->id;
    o->tree     = x->tree->id;
    snprintf(o->name, sizeof(o->name), "srvsvc");
    x->related_file = o->id;

    uint8_t *b = x->body;

    memset(b, 0, 88);
    put16(b, 89);
    put32(b + 4, SMB_FILE_OPENED);
    put32(b + 56, SMB_ATTR_NORMAL);
    put64(b + 64, o->id);
    put64(b + 72, o->id);
    *length = 88;
    return SMB_STATUS_SUCCESS;
}

/** Writes PDU @p pdu to pipe @p o: its answer waits to be read. */
static bool pipe_write(server_open *o, const uint8_t *pdu, size_t length)
{
    rpc_shares shares = shares_of();

    o->pipe_at     = 0;
    o->pipe_length = rpc_handle(&o->rpc, &shares, pdu, length, o->pipe_out, PIPE_OUT_MAX);
    return o->pipe_length != 0;
}

/** Takes up to @p wanted bytes of pipe @p o's answer to @p out: BUFFER_OVERFLOW when more is left. */
static uint32_t pipe_read(server_open *o, uint8_t *out, size_t wanted, size_t *got)
{
    size_t left = o->pipe_length - o->pipe_at;

    *got = 0;

    if(!left) return SMB_STATUS_END_OF_FILE;

    *got = left < wanted ? left : wanted;
    memcpy(out, o->pipe_out + o->pipe_at, *got);
    o->pipe_at += *got;
    return *got < left ? SMB_STATUS_BUFFER_OVERFLOW : SMB_STATUS_SUCCESS;
}

/** DOS's sharing mode that keeps from other opens what a CREATE's ShareAccess does not give them. */
static unsigned sharing_of(uint32_t share)
{
    switch(share & (SMB_FILE_SHARE_READ | SMB_FILE_SHARE_WRITE))
    {
        case SMB_FILE_SHARE_READ | SMB_FILE_SHARE_WRITE:
            return DOS64_OPEN_SHARE_DENY_NONE;
        case SMB_FILE_SHARE_READ:
            return DOS64_OPEN_SHARE_DENY_WRITE;
        case SMB_FILE_SHARE_WRITE:
            return DOS64_OPEN_SHARE_DENY_READ;
        default:
            return DOS64_OPEN_SHARE_DENY_ALL;
    }
}

static uint32_t create(call *x, size_t *length)
{
    const uint8_t *r = x->request + HEADER;
    char           name[SERVER_PATH_MAX], path[SERVER_PATH_MAX];

    if(!x->tree) return SMB_STATUS_NETWORK_NAME_DELETED;

    if(x->length < HEADER + 56) return SMB_STATUS_INVALID_PARAMETER;

    uint32_t access = get32(r + 24), attributes = get32(r + 28), share_access = get32(r + 32),
             disposition = get32(r + 36), options = get32(r + 40);

    if(!name_of(x->request, x->length, get16(r + 44), get16(r + 46), name, sizeof(name)))
        return SMB_STATUS_OBJECT_NAME_INVALID;

    // IPC$ has one pipe, srvsvc, the server service.
    if(x->tree->share < 0) return open_pipe(x, name, length);

    const server_share *share = &server.config.shares[x->tree->share];

    // Streams other than the file's own do not exist on DOS64's file systems.
    char *colon = strchr(name, ':');

    if(colon)
    {
        if(strcmp(colon, "::$DATA") && strcmp(colon, ":$DATA")) return SMB_STATUS_OBJECT_NAME_NOT_FOUND;

        *colon = '\0';
    }

    if(!files_path(share->path, name, path, sizeof(path))) return SMB_STATUS_OBJECT_NAME_INVALID;

    files_info info;
    bool       exists = info_of(path, &info), is_directory = exists && (info.attributes & SMB_ATTR_DIRECTORY);
    uint32_t   action = SMB_FILE_OPENED;

    server_open *o = NULL;

    for(int i = 0; i < SERVER_OPENS && !o; i++)
        if(!x->c->opens[i].id) o = &x->c->opens[i];

    if(!o) return SMB_STATUS_REQUEST_NOT_ACCEPTED;

    bool want_directory = (options & SMB_FILE_DIRECTORY_FILE) != 0;

    if(want_directory && exists && !is_directory) return SMB_STATUS_NOT_A_DIRECTORY;

    if((options & SMB_FILE_NON_DIRECTORY_FILE) && is_directory) return SMB_STATUS_FILE_IS_A_DIRECTORY;

    if(exists && disposition == SMB_FILE_CREATE) return SMB_STATUS_OBJECT_NAME_COLLISION;

    if(!exists && (disposition == SMB_FILE_OPEN || disposition == SMB_FILE_OVERWRITE))
    {
        // A missing directory on the way is another error than a missing file.
        char  parent[SERVER_PATH_MAX];
        char *slash;

        snprintf(parent, sizeof(parent), "%s", path);
        slash = strrchr(parent, '\\');

        if(slash && slash > parent + 2)
        {
            *slash = '\0';

            files_info up;

            if(!info_of(parent, &up)) return SMB_STATUS_OBJECT_PATH_NOT_FOUND;
        }

        return SMB_STATUS_OBJECT_NAME_NOT_FOUND;
    }

    memset(o, 0, sizeof(*o));
    o->handle = o->search = -1;

    if(want_directory || is_directory)
    {
        if(!exists)
        {
            int64_t r2 = dos64_mkdir(path);

            if(r2 < 0) return status_of(r2);

            action = SMB_FILE_CREATED;
        }

        o->directory = true;
    }
    else
    {
        bool     read  = (access & (SMB_FILE_READ_DATA | SMB_FILE_EXECUTE | SMB_GENERIC_READ | SMB_GENERIC_EXECUTE |
                                    SMB_GENERIC_ALL | SMB_FILE_MAXIMUM_ALLOWED)) != 0;
        bool     write = (access & (SMB_FILE_WRITE_DATA | SMB_FILE_APPEND_DATA | SMB_GENERIC_WRITE | SMB_GENERIC_ALL |
                                    SMB_FILE_MAXIMUM_ALLOWED)) != 0;
        unsigned flags = read && write ? DOS64_OPEN_READ_WRITE : write ? DOS64_OPEN_WRITE : DOS64_OPEN_READ;

        switch(disposition)
        {
            case SMB_FILE_SUPERSEDE:
            case SMB_FILE_OVERWRITE_IF:
                flags |= DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE;
                action = exists ? (disposition == SMB_FILE_SUPERSEDE ? SMB_FILE_SUPERSEDED : SMB_FILE_OVERWRITTEN)
                                : SMB_FILE_CREATED;
                break;
            case SMB_FILE_OVERWRITE:
                flags |= DOS64_OPEN_TRUNCATE;
                action = SMB_FILE_OVERWRITTEN;
                break;
            case SMB_FILE_CREATE:
                flags |= DOS64_OPEN_CREATE | DOS64_OPEN_EXCLUSIVE;
                action = SMB_FILE_CREATED;
                break;
            case SMB_FILE_OPEN_IF:
                flags |= DOS64_OPEN_CREATE;
                action = exists ? SMB_FILE_OPENED : SMB_FILE_CREATED;
                break;
            default:
                break;
        }

        bool changes = (flags & (DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE)) != 0;

        // Creating or truncating needs writing.
        if(changes) flags = (flags & ~DOS64_OPEN_ACCESS) | (write && !read ? DOS64_OPEN_WRITE : DOS64_OPEN_READ_WRITE);

        o->sharing = sharing_of(share_access);

        // An open for the file's attributes, times or name holds no handle: it neither reads nor writes, and Windows
        // lets it through whatever others share.
        if(read || write || changes)
        {
            unsigned dos_attributes =
                attributes & (SMB_ATTR_READONLY | SMB_ATTR_HIDDEN | SMB_ATTR_SYSTEM | SMB_ATTR_ARCHIVE);
            int64_t handle = dos64_open(path, flags | o->sharing, dos_attributes);

            // MAXIMUM_ALLOWED takes reading when writing is refused.
            if(handle < 0 && (access & SMB_FILE_MAXIMUM_ALLOWED) && !changes)
                handle = dos64_open(path, DOS64_OPEN_READ | o->sharing, 0), flags = DOS64_OPEN_READ;

            if(handle < 0) return status_of(handle);

            o->handle = handle;
        }

        o->writable = (flags & DOS64_OPEN_ACCESS) != DOS64_OPEN_READ;
    }

    o->id              = ++server.next_id;
    o->session         = x->session->id;
    o->tree            = x->tree->id;
    o->delete_on_close = (options & SMB_FILE_DELETE_ON_CLOSE) != 0;
    snprintf(o->path, sizeof(o->path), "%s", path);
    snprintf(o->name, sizeof(o->name), "%s", name);
    info_of(path, &info);
    x->related_file = o->id;

    uint8_t *b = x->body;

    memset(b, 0, 88);
    put16(b, 89);
    put32(b + 4, action);
    put_times(b + 8, &info);
    put64(b + 64, o->id);
    put64(b + 72, o->id);
    *length = 88;
    return SMB_STATUS_SUCCESS;
}

static uint32_t close_file(call *x, size_t *length)
{
    const uint8_t *r = x->request + HEADER;

    if(x->length < HEADER + 24) return SMB_STATUS_INVALID_PARAMETER;

    server_open *o = open_of(x, get64(r + 8));

    if(!o) return SMB_STATUS_FILE_CLOSED;

    uint16_t flags = get16(r + 2);
    uint8_t *b     = x->body;
    char     path[SERVER_PATH_MAX];
    bool     deleting = o->delete_on_close;

    snprintf(path, sizeof(path), "%s", o->path);
    close_open(o);
    memset(b, 0, 60);
    put16(b, 60);

    files_info info;

    if((flags & CLOSE_POSTQUERY_ATTRIB) && !deleting && info_of(path, &info))
    {
        put16(b + 2, CLOSE_POSTQUERY_ATTRIB);
        put_times(b + 8, &info);
    }

    *length = 60;
    return SMB_STATUS_SUCCESS;
}

/// READ, WRITE and FLUSH.

static uint32_t read_file(call *x, size_t *length)
{
    const uint8_t *r = x->request + HEADER;

    if(x->length < HEADER + 48) return SMB_STATUS_INVALID_PARAMETER;

    server_open *o = open_of(x, get64(r + 16));

    if(!o) return SMB_STATUS_FILE_CLOSED;

    if(o->directory) return SMB_STATUS_INVALID_DEVICE_REQUEST;

    uint32_t wanted = get32(r + 4);
    uint64_t offset = get64(r + 8);

    if(wanted > SERVER_IO_MAX || wanted > x->room - 16) return SMB_STATUS_INVALID_PARAMETER;

    if(o->pipe)
    {
        size_t   got    = 0;
        uint32_t status = pipe_read(o, x->body + 16, wanted, &got);

        if(!got) return status;

        memset(x->body, 0, 16);
        put16(x->body, 17);
        x->body[2] = HEADER + 16;
        put32(x->body + 4, (uint32_t)got);
        *length = 16 + got;
        return status;
    }

    if(o->handle < 0) return SMB_STATUS_ACCESS_DENIED;

    if(dos64_seek(o->handle, (int64_t)offset, DOS64_SEEK_SET) < 0) return SMB_STATUS_INVALID_PARAMETER;

    int64_t got = dos64_read(o->handle, x->body + 16, wanted);

    if(got < 0) return status_of(got);

    if(got == 0 && wanted) return READ_EOF_STATUS;

    uint8_t *b = x->body;

    memset(b, 0, 16);
    put16(b, 17);
    b[2] = HEADER + 16;
    put32(b + 4, (uint32_t)got);
    *length = 16 + (size_t)got;
    return SMB_STATUS_SUCCESS;
}

static uint32_t write_file(call *x, size_t *length)
{
    const uint8_t *r = x->request + HEADER;

    if(x->length < HEADER + 48) return SMB_STATUS_INVALID_PARAMETER;

    server_open *o = open_of(x, get64(r + 16));

    if(!o) return SMB_STATUS_FILE_CLOSED;

    if(o->directory) return SMB_STATUS_INVALID_DEVICE_REQUEST;

    if(!o->writable || (!o->pipe && o->handle < 0)) return SMB_STATUS_ACCESS_DENIED;

    size_t   data_offset = get16(r + 2), size = get32(r + 4);
    uint64_t offset = get64(r + 8);

    if(data_offset > x->length || size > x->length - data_offset) return SMB_STATUS_INVALID_PARAMETER;

    if(o->pipe && !pipe_write(o, x->request + data_offset, size)) return SMB_STATUS_INVALID_PARAMETER;

    if(!o->pipe && dos64_seek(o->handle, (int64_t)offset, DOS64_SEEK_SET) < 0) return SMB_STATUS_INVALID_PARAMETER;

    int64_t written = o->pipe ? (int64_t)size : size ? dos64_write(o->handle, x->request + data_offset, size) : 0;

    if(written < 0) return status_of(written);

    if((size_t)written < size) return SMB_STATUS_DISK_FULL;

    uint8_t *b = x->body;

    memset(b, 0, 16);
    put16(b, 17);
    put32(b + 4, (uint32_t)written);
    *length = 16;
    return SMB_STATUS_SUCCESS;
}

static uint32_t flush(call *x, size_t *length)
{
    if(x->length < HEADER + 24) return SMB_STATUS_INVALID_PARAMETER;

    server_open *o = open_of(x, get64(x->request + HEADER + 8));

    if(!o) return SMB_STATUS_FILE_CLOSED;

    if(o->handle >= 0) dos64_flush(o->handle);

    put16(x->body, 4);
    put16(x->body + 2, 0);
    *length = 4;
    return SMB_STATUS_SUCCESS;
}

/// QUERY_DIRECTORY.

/** One directory entry in @p info_class's layout at @p out: its size, 8-aligned, or 0 when it does not fit. */
static size_t directory_entry(uint8_t info_class, const char *name, const char *short_name, const files_info *info,
                              uint64_t index, uint8_t *out, size_t room)
{
    uint8_t name16[SERVER_NAME_MAX * 8];
    size_t  name_length = utf16(name, name16, sizeof(name16)), fixed;

    switch(info_class)
    {
        case SMB2_FILE_DIRECTORY_INFORMATION:
            fixed = 64;
            break;
        case SMB2_FILE_FULL_DIRECTORY_INFO:
            fixed = 68;
            break;
        case SMB2_FILE_ID_FULL_DIRECTORY_INFO:
            fixed = 80;
            break;
        case SMB2_FILE_BOTH_DIRECTORY_INFO:
            fixed = 94;
            break;
        case SMB2_FILE_ID_BOTH_DIRECTORY_INFO:
            fixed = 104;
            break;
        case SMB2_FILE_NAMES_INFORMATION:
            fixed = 12;
            break;
        default:
            return 0;
    }

    size_t size = (fixed + name_length + 7) & ~(size_t)7;

    if(fixed + name_length > room) return 0;

    memset(out, 0, size <= room ? size : fixed + name_length);
    put32(out + 4, (uint32_t)index);

    if(info_class == SMB2_FILE_NAMES_INFORMATION)
    {
        put32(out + 8, (uint32_t)name_length);
        memcpy(out + 12, name16, name_length);
        return size <= room ? size : fixed + name_length;
    }

    put64(out + 8, info->created);
    put64(out + 16, info->accessed);
    put64(out + 24, info->written);
    put64(out + 32, info->changed);
    put64(out + 40, info->size);
    put64(out + 48, info->allocation);
    put32(out + 56, info->attributes);
    put32(out + 60, (uint32_t)name_length);

    if(info_class == SMB2_FILE_BOTH_DIRECTORY_INFO || info_class == SMB2_FILE_ID_BOTH_DIRECTORY_INFO)
    {
        uint8_t short16[64];
        size_t  short_length = short_name && *short_name ? utf16(short_name, short16, 24) : 0;

        out[68] = (uint8_t)short_length;
        memcpy(out + 70, short16, short_length);

        if(info_class == SMB2_FILE_ID_BOTH_DIRECTORY_INFO) put64(out + 96, index + 1);
    }
    else if(info_class == SMB2_FILE_ID_FULL_DIRECTORY_INFO)
        put64(out + 72, index + 1);

    memcpy(out + fixed, name16, name_length);
    return size <= room ? size : fixed + name_length;
}

/** The next entry of a listing: "." and ".." first, then the search's. False at the end. */
static bool next_entry(server_open *o, char *name, char *short_name, files_info *info, dos64_find_data *found)
{
    if(o->search_next < 2)
    {
        bool match_dot = dos64_match_name(o->pattern, o->search_next ? ".." : ".") > 0;

        if(match_dot)
        {
            snprintf(name, SERVER_NAME_MAX * 4, "%s", o->search_next ? ".." : ".");
            short_name[0] = '\0';
            info_of(o->path, info);
            return true;
        }

        return false;
    }

    for(;;)
    {
        if(!o->has_pending)
        {
            if(o->search_done) return false;

            int64_t r;

            if(o->search < 0)
            {
                char pattern[SERVER_PATH_MAX];

                snprintf(pattern, sizeof(pattern), "%s%s%s", o->path, o->path[strlen(o->path) - 1] == '\\' ? "" : "\\",
                         o->pattern);
                o->search =
                    dos64_find_first(pattern, DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_DIRECTORY, found);
                r = o->search;
            }
            else
                r = dos64_find_next(o->search, found);

            if(r < 0)
            {
                o->search_done = true;
                return false;
            }
        }

        o->has_pending = false;

        if(!strcmp(found->name, ".") || !strcmp(found->name, "..")) continue;

        snprintf(name, SERVER_NAME_MAX * 4, "%s", found->name);
        snprintf(short_name, 13 * 6, "%s", strcmp(found->short_name, found->name) ? found->short_name : "");
        files_info_of(&found->info, info);
        return true;
    }
}

static uint32_t query_directory(call *x, size_t *length)
{
    const uint8_t *r = x->request + HEADER;

    if(x->length < HEADER + 32) return SMB_STATUS_INVALID_PARAMETER;

    server_open *o = open_of(x, get64(r + 8));

    if(!o) return SMB_STATUS_FILE_CLOSED;

    if(!o->directory) return SMB_STATUS_INVALID_PARAMETER;

    uint8_t info_class = r[2], flags = r[3];
    size_t  room = get32(r + 28);
    char    pattern[SERVER_NAME_MAX * 4];

    if(!name_of(x->request, x->length, get16(r + 24), get16(r + 26), pattern, sizeof(pattern)))
        return SMB_STATUS_INVALID_PARAMETER;

    if(room > x->room - 8) room = x->room - 8;

    // A new pattern, or asking again, starts the listing over.
    bool started = false;

    if((flags & (QUERY_RESTART_SCANS | QUERY_REOPEN)) || (pattern[0] && strcmp(pattern, o->pattern)) || !o->pattern[0])
    {
        if(o->search >= 0) dos64_find_close(o->search);

        o->search      = -1;
        o->search_next = 0;
        o->search_done = o->has_pending = false;
        snprintf(o->pattern, sizeof(o->pattern), "%s", pattern[0] ? pattern : "*");
        started = true;
    }

    _Static_assert(sizeof(dos64_find_data) <= sizeof(o->pending), "a pending entry must fit");

    dos64_find_data *found = (dos64_find_data *)o->pending;
    uint8_t         *out = x->body + 8, *last = NULL;
    size_t           used = 0;
    char             name[SERVER_NAME_MAX * 4], short_name[13 * 6];
    files_info       info;

    for(;;)
    {
        unsigned index = o->search_next;

        if(!next_entry(o, name, short_name, &info, found))
        {
            // "." and ".." are left out when the pattern does not match them.
            if(index < 2)
            {
                o->search_next++;
                continue;
            }

            break;
        }

        size_t size = directory_entry(info_class, name, short_name, &info, index, out + used, room - used);

        if(!size)
        {
            if(!used && info_class != SMB2_FILE_DIRECTORY_INFORMATION && info_class != SMB2_FILE_FULL_DIRECTORY_INFO &&
               info_class != SMB2_FILE_ID_FULL_DIRECTORY_INFO && info_class != SMB2_FILE_BOTH_DIRECTORY_INFO &&
               info_class != SMB2_FILE_ID_BOTH_DIRECTORY_INFO && info_class != SMB2_FILE_NAMES_INFORMATION)
                return SMB_STATUS_INVALID_INFO_CLASS;

            // It waits for the next answer.
            if(index >= 2) o->has_pending = true;

            if(!used) return SMB_STATUS_BUFFER_OVERFLOW;

            break;
        }

        if(last) put32(last, (uint32_t)(out + used - last));

        last = out + used;
        used += size;
        o->search_next++;

        if(flags & QUERY_RETURN_SINGLE_ENTRY) break;
    }

    if(!used) return started ? SMB_STATUS_NO_SUCH_FILE : SMB_STATUS_NO_MORE_FILES;

    put16(x->body, 9);
    put16(x->body + 2, HEADER + 8);
    put32(x->body + 4, (uint32_t)used);
    *length = 8 + used;
    return SMB_STATUS_SUCCESS;
}

/// QUERY_INFO.

/** The drive of DOS64 path @p path: 1 for A:. */
static int drive_of(const char *path)
{
    int letter = path[0] >= 'a' && path[0] <= 'z' ? path[0] - 32 : path[0];

    return path[1] == ':' && letter >= 'A' && letter <= 'Z' ? letter - 'A' + 1 : 0;
}

/** A file's information of @p info_class at @p out: its size, or 0 for a class not served. */
static size_t file_information(server_open *o, uint8_t info_class, const files_info *info, uint8_t *out, size_t room)
{
    uint8_t buffer[SERVER_PATH_MAX * 2 + 256];
    size_t  n = 0;

    memset(buffer, 0, sizeof(buffer));

    switch(info_class)
    {
        case SMB2_FILE_BASIC_INFORMATION:
            put64(buffer, info->created);
            put64(buffer + 8, info->accessed);
            put64(buffer + 16, info->written);
            put64(buffer + 24, info->changed);
            put32(buffer + 32, info->attributes);
            n = 40;
            break;
        case SMB2_FILE_STANDARD_INFORMATION:
            put64(buffer, info->allocation);
            put64(buffer + 8, info->size);
            put32(buffer + 16, 1);
            buffer[20] = o->delete_on_close;
            buffer[21] = o->directory;
            n          = 24;
            break;
        case SMB2_FILE_INTERNAL_INFORMATION:
            put64(buffer, o->id);
            n = 8;
            break;
        case SMB2_FILE_EA_INFORMATION:
        case SMB2_FILE_MODE_INFORMATION:
        case SMB2_FILE_ALIGNMENT_INFORMATION:
            n = 4;
            break;
        case SMB2_FILE_ACCESS_INFORMATION:
            put32(buffer, o->writable || o->directory ? 0x001F01FFu : 0x00120089u);
            n = 4;
            break;
        case SMB2_FILE_POSITION_INFORMATION:
            n = 8;
            break;
        case SMB2_FILE_NETWORK_OPEN_INFORMATION:
            put64(buffer, info->created);
            put64(buffer + 8, info->accessed);
            put64(buffer + 16, info->written);
            put64(buffer + 24, info->changed);
            put64(buffer + 32, info->allocation);
            put64(buffer + 40, info->size);
            put32(buffer + 48, info->attributes);
            n = 56;
            break;
        case SMB2_FILE_ATTRIBUTE_TAG_INFO:
            put32(buffer, info->attributes);
            n = 8;
            break;
        case SMB2_FILE_STREAM_INFORMATION:
            // A file has its data stream, a directory none.
            if(!o->directory)
            {
                size_t name = utf16("::$DATA", buffer + 24, 64);

                put32(buffer + 4, (uint32_t)name);
                put64(buffer + 8, info->size);
                put64(buffer + 16, info->allocation);
                n = 24 + name;
            }
            break;
        case SMB2_FILE_ALL_INFORMATION:
        {
            uint8_t name[SERVER_PATH_MAX * 2];
            char    with_root[SERVER_PATH_MAX + 2];

            snprintf(with_root, sizeof(with_root), "\\%s", o->name);

            size_t name_length = utf16(with_root, name, sizeof(name));

            put64(buffer, info->created);
            put64(buffer + 8, info->accessed);
            put64(buffer + 16, info->written);
            put64(buffer + 24, info->changed);
            put32(buffer + 32, info->attributes);
            put64(buffer + 40, info->allocation);
            put64(buffer + 48, info->size);
            put32(buffer + 56, 1);
            buffer[60] = o->delete_on_close;
            buffer[61] = o->directory;
            put64(buffer + 64, o->id);
            put32(buffer + 76, o->writable || o->directory ? 0x001F01FFu : 0x00120089u);
            put32(buffer + 96, (uint32_t)name_length);
            memcpy(buffer + 100, name, name_length);
            n = 100 + name_length;
            break;
        }
        case SMB2_FILE_ALTERNATE_NAME_INFO:
        {
            char short_path[SERVER_PATH_MAX];

            if(dos64_short_name(o->path, short_path, sizeof(short_path)) < 0) return 0;

            const char *slash = strrchr(short_path, '\\');
            size_t      name  = utf16(slash ? slash + 1 : short_path, buffer + 4, 64);

            put32(buffer, (uint32_t)name);
            n = 4 + name;
            break;
        }
        default:
            return 0;
    }

    // An empty answer is still one: a directory's streams.
    if(!n && info_class == SMB2_FILE_STREAM_INFORMATION) return SIZE_MAX;

    memcpy(out, buffer, n < room ? n : room);
    return n;
}

/** A file system's information of @p info_class: its size, or 0 for a class not served. */
static size_t fs_information(server_open *o, uint8_t info_class, uint8_t *out, size_t room)
{
    dos64_drive_info drive;
    uint8_t          buffer[256];
    size_t           n = 0;
    uint64_t         bytes_per_unit, total, available;

    memset(buffer, 0, sizeof(buffer));

    if(dos64_get_drive_info(drive_of(o->path), &drive) < 0) memset(&drive, 0, sizeof(drive));

    bytes_per_unit = drive.cluster_size ? drive.cluster_size : 4096;
    total          = drive.clusters;
    available      = drive.free_clusters;

    switch(info_class)
    {
        case SMB2_FS_VOLUME_INFORMATION:
        {
            size_t label = utf16(drive.label, buffer + 18, 128);

            put32(buffer + 8, drive.serial);
            put32(buffer + 12, (uint32_t)label);
            n = 18 + label;
            break;
        }
        case SMB2_FS_SIZE_INFORMATION:
            put64(buffer, total);
            put64(buffer + 8, available);
            put32(buffer + 16, (uint32_t)(bytes_per_unit / 512));
            put32(buffer + 20, 512);
            n = 24;
            break;
        case SMB2_FS_FULL_SIZE_INFORMATION:
            put64(buffer, total);
            put64(buffer + 8, available);
            put64(buffer + 16, available);
            put32(buffer + 24, (uint32_t)(bytes_per_unit / 512));
            put32(buffer + 28, 512);
            n = 32;
            break;
        case SMB2_FS_DEVICE_INFORMATION:
            put32(buffer, FILE_DEVICE_DISK);
            n = 8;
            break;
        case SMB2_FS_ATTRIBUTE_INFORMATION:
        {
            size_t name = utf16(drive.filesystem[0] ? drive.filesystem : "FAT", buffer + 12, 64);

            put32(buffer, FS_CASE_PRESERVED_NAMES | FS_UNICODE_ON_DISK);
            put32(buffer + 4, 255);
            put32(buffer + 8, (uint32_t)name);
            n = 12 + name;
            break;
        }
        case SMB2_FS_SECTOR_SIZE_INFORMATION:
            for(int i = 0; i < 4; i++) put32(buffer + 4 * i, 512);

            n = 28;
            break;
        default:
            return 0;
    }

    memcpy(out, buffer, n < room ? n : room);
    return n;
}

static uint32_t query_info(call *x, size_t *length)
{
    const uint8_t *r = x->request + HEADER;

    if(x->length < HEADER + 40) return SMB_STATUS_INVALID_PARAMETER;

    server_open *o = open_of(x, get64(r + 24));

    if(!o) return SMB_STATUS_FILE_CLOSED;

    uint8_t    type = r[2], info_class = r[3];
    size_t     room = get32(r + 4), n;
    files_info info;

    if(room > x->room - 8) room = x->room - 8;

    if(type == SMB2_INFO_FILE)
    {
        // A pipe has no file behind it: no times, no size.
        if(o->pipe)
        {
            memset(&info, 0, sizeof(info));
            info.attributes = SMB_ATTR_NORMAL;
        }
        else if(!info_of(o->path, &info))
            return SMB_STATUS_OBJECT_NAME_NOT_FOUND;

        n = file_information(o, info_class, &info, x->body + 8, room);
    }
    else if(type == SMB2_INFO_FILESYSTEM)
        n = fs_information(o, info_class, x->body + 8, room);
    else if(type == SMB2_INFO_SECURITY)
    {
        // A self-relative descriptor without a DACL: everyone may do anything, as DOS64 has no users.
        static const uint8_t descriptor[20] = {1, 0, 0x04, 0x80};

        n = sizeof(descriptor);
        memcpy(x->body + 8, descriptor, n < room ? n : room);
    }
    else
        return SMB_STATUS_INVALID_PARAMETER;

    if(!n) return SMB_STATUS_INVALID_INFO_CLASS;

    if(n == SIZE_MAX) n = 0;

    uint32_t status = SMB_STATUS_SUCCESS;

    if(n > room)
    {
        // Fixed-size classes need their whole size; others are cut.
        if(info_class != SMB2_FILE_ALL_INFORMATION && type == SMB2_INFO_FILE) return SMB_STATUS_INFO_LENGTH_MISMATCH;

        n      = room;
        status = SMB_STATUS_BUFFER_OVERFLOW;
    }

    put16(x->body, 9);
    put16(x->body + 2, HEADER + 8);
    put32(x->body + 4, (uint32_t)n);
    *length = 8 + n;
    return status;
}

/// SET_INFO.

static uint32_t set_times(server_open *o, const uint8_t *p)
{
    dos64_time        times[3];
    const dos64_time *set[3]    = {NULL, NULL, NULL};
    uint64_t          values[3] = {get64(p), get64(p + 16), get64(p + 8)};  // Created, written, accessed.

    // 0 leaves a time as it is; -1 and -2 ask that it not change.
    for(int i = 0; i < 3; i++)
        if(values[i] && values[i] < 0xFFFFFFFFFFFFFFFEull)
        {
            files_from_filetime(values[i], &times[i]);
            set[i] = &times[i];
        }

    if(!set[0] && !set[1] && !set[2]) return SMB_STATUS_SUCCESS;

    int64_t r = o->handle >= 0 ? dos64_set_file_times(o->handle, set[0], set[1], set[2])
                               : dos64_set_times(o->path, set[0], set[1], set[2]);

    return r < 0 ? status_of(r) : SMB_STATUS_SUCCESS;
}

static uint32_t rename_open(call *x, server_open *o, const uint8_t *p, size_t size)
{
    char name[SERVER_PATH_MAX], path[SERVER_PATH_MAX];

    if(size < 20) return SMB_STATUS_INVALID_PARAMETER;

    bool   replace = p[0] != 0;
    size_t length  = get32(p + 16);

    if(length > size - 20 || !smb_utf8(p + 20, length, name, sizeof(name))) return SMB_STATUS_INVALID_PARAMETER;

    if(!files_path(server.config.shares[x->tree->share].path, name, path, sizeof(path)))
        return SMB_STATUS_OBJECT_NAME_INVALID;

    files_info info;

    if(info_of(path, &info))
    {
        // The same file under another case is a rename too.
        if(!replace && dos64_stricmp(path, o->path)) return SMB_STATUS_OBJECT_NAME_COLLISION;

        if(replace && dos64_stricmp(path, o->path))
        {
            if(info.attributes & SMB_ATTR_DIRECTORY) return SMB_STATUS_ACCESS_DENIED;

            int64_t r = dos64_delete(path);

            if(r < 0) return status_of(r);
        }
    }

    // DOS64 renames closed files: the handle is closed around it and opened again, its locks lost.
    unsigned mode = (o->writable ? DOS64_OPEN_READ_WRITE : DOS64_OPEN_READ) | o->sharing;

    if(o->handle >= 0) dos64_close(o->handle);

    int64_t r = dos64_rename(o->path, path);

    if(r >= 0)
    {
        snprintf(o->path, sizeof(o->path), "%s", path);
        snprintf(o->name, sizeof(o->name), "%s", name);
    }

    if(o->handle >= 0) o->handle = dos64_open(o->path, mode, 0);

    return r < 0 ? status_of(r) : SMB_STATUS_SUCCESS;
}

static uint32_t set_info(call *x, size_t *length)
{
    const uint8_t *r = x->request + HEADER;

    if(x->length < HEADER + 32) return SMB_STATUS_INVALID_PARAMETER;

    server_open *o = open_of(x, get64(r + 16));

    if(!o) return SMB_STATUS_FILE_CLOSED;

    uint8_t  type = r[2], info_class = r[3];
    size_t   size = get32(r + 4), offset = get16(r + 8);
    uint32_t status = SMB_STATUS_SUCCESS;

    if(offset > x->length || size > x->length - offset) return SMB_STATUS_INVALID_PARAMETER;

    const uint8_t *p = x->request + offset;

    if(type == SMB2_INFO_SECURITY)
        status = SMB_STATUS_SUCCESS;
    else if(type != SMB2_INFO_FILE)
        status = SMB_STATUS_NOT_SUPPORTED;
    else
        switch(info_class)
        {
            case SMB2_FILE_BASIC_INFORMATION:
                if(size < 36) return SMB_STATUS_INFO_LENGTH_MISMATCH;

                status = set_times(o, p);

                if(status == SMB_STATUS_SUCCESS && get32(p + 32))
                {
                    unsigned attributes =
                        get32(p + 32) & (SMB_ATTR_READONLY | SMB_ATTR_HIDDEN | SMB_ATTR_SYSTEM | SMB_ATTR_ARCHIVE);
                    int64_t result = dos64_set_attributes(o->path, attributes);

                    if(result < 0) status = status_of(result);
                }
                break;
            case SMB2_FILE_RENAME_INFORMATION:
                status = rename_open(x, o, p, size);
                break;
            case SMB2_FILE_DISPOSITION_INFORMATION:
            case SMB2_FILE_DISPOSITION_INFO_EX:
                if(size < 1) return SMB_STATUS_INFO_LENGTH_MISMATCH;

                o->delete_on_close = (p[0] & 1) != 0;

                // A directory must be empty to go.
                if(o->delete_on_close && o->directory)
                {
                    char            pattern[SERVER_PATH_MAX];
                    dos64_find_data entry;
                    bool            empty = true;

                    snprintf(pattern, sizeof(pattern), "%s\\*", o->path);

                    int64_t search =
                        dos64_find_first(pattern, DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_DIRECTORY, &entry);

                    for(int64_t more = search; more >= 0 && empty; more = dos64_find_next(search, &entry))
                        empty = !strcmp(entry.name, ".") || !strcmp(entry.name, "..");

                    if(search >= 0) dos64_find_close(search);

                    if(!empty)
                    {
                        o->delete_on_close = false;
                        status             = SMB_STATUS_DIRECTORY_NOT_EMPTY;
                    }
                }
                break;
            case SMB2_FILE_END_OF_FILE_INFORMATION:
                if(size < 8) return SMB_STATUS_INFO_LENGTH_MISMATCH;

                if(o->handle < 0 || !o->writable) return SMB_STATUS_ACCESS_DENIED;

                if(dos64_seek(o->handle, (int64_t)get64(p), DOS64_SEEK_SET) < 0 || dos64_truncate(o->handle) < 0)
                    status = SMB_STATUS_DISK_FULL;
                break;
            case SMB2_FILE_ALLOCATION_INFORMATION:
            case SMB2_FILE_POSITION_INFORMATION:
            case SMB2_FILE_MODE_INFORMATION:
                break;
            default:
                status = SMB_STATUS_INVALID_INFO_CLASS;
        }

    if(status != SMB_STATUS_SUCCESS) return status;

    put16(x->body, 2);
    *length = 2;
    return SMB_STATUS_SUCCESS;
}

/// IOCTL, and the commands that need little.

static uint32_t ioctl(call *x, size_t *length)
{
    const uint8_t *r = x->request + HEADER;

    if(x->length < HEADER + 56) return SMB_STATUS_INVALID_PARAMETER;

    uint32_t code = get32(r + 4);
    uint8_t *b    = x->body;

    if(code == FSCTL_DFS_GET_REFERRALS) return SMB_STATUS_FS_DRIVER_REQUIRED;

    // A pipe's request in, its answer out, in one go; what does not fit is left for READ.
    if(code == FSCTL_PIPE_TRANSCEIVE)
    {
        server_open *o  = open_of(x, get64(r + 8));
        size_t       in = get32(r + 24), count = get32(r + 28), most = get32(r + 44), got = 0;

        if(!o || !o->pipe) return SMB_STATUS_INVALID_DEVICE_REQUEST;

        if(in > x->length || count > x->length - in || !pipe_write(o, x->request + in, count))
            return SMB_STATUS_INVALID_PARAMETER;

        if(most > x->room - 48) most = x->room - 48;

        uint32_t status = pipe_read(o, b + 48, most, &got);

        memset(b, 0, 48);
        put16(b, 49);
        put32(b + 4, code);
        memcpy(b + 8, r + 8, 16);
        put32(b + 24, HEADER + 48);
        put32(b + 32, HEADER + 48);
        put32(b + 36, (uint32_t)got);
        *length = 48 + got;
        return status == SMB_STATUS_END_OF_FILE ? SMB_STATUS_SUCCESS : status;
    }

    if(code != FSCTL_VALIDATE_NEGOTIATE_INFO) return SMB_STATUS_NOT_SUPPORTED;

    // The answer repeats what NEGOTIATE settled, signed, so that no one in between can have changed it.
    memset(b, 0, 48 + 24);
    put16(b, 49);
    put32(b + 4, code);
    memcpy(b + 8, r + 8, 16);
    put32(b + 32, HEADER + 48);
    put32(b + 36, 24);
    put32(b + 48, x->c->capabilities);
    memcpy(b + 52, server.guid, 16);
    put16(b + 68, SMB2_SIGNING_ENABLED | SMB2_SIGNING_REQUIRED);
    put16(b + 70, x->c->dialect);
    *length = 48 + 24;
    return SMB_STATUS_SUCCESS;
}

/** LOCK: locks or unlocks ranges of a file with DOS64's record locks, the open their owner. */
static uint32_t lock(call *x, size_t *length)
{
    const uint8_t *r = x->request + HEADER;

    if(x->length < HEADER + 48) return SMB_STATUS_INVALID_PARAMETER;

    unsigned count = get16(r + 2);

    if(!count || (x->length - HEADER - 24) / 24 < count) return SMB_STATUS_INVALID_PARAMETER;

    server_open *o = open_of(x, get64(r + 8));

    if(!o) return SMB_STATUS_FILE_CLOSED;

    if(o->directory || o->pipe) return SMB_STATUS_INVALID_DEVICE_REQUEST;

    if(o->handle < 0) return SMB_STATUS_ACCESS_DENIED;

    const uint8_t *e         = r + 24;
    bool           unlocking = (get32(e + 16) & SMB2_LOCKFLAG_UNLOCK) != 0;

    // A request either unlocks or locks; several locks at once must not wait.
    for(unsigned i = 0; i < count; i++)
    {
        uint32_t flags = get32(e + i * 24 + 16);
        uint64_t start = get64(e + i * 24), size = get64(e + i * 24 + 8);

        if(unlocking ? flags != SMB2_LOCKFLAG_UNLOCK
                     : (flags & ~SMB2_LOCKFLAG_FAIL_IMMEDIATELY) != SMB2_LOCKFLAG_SHARED &&
                           (flags & ~SMB2_LOCKFLAG_FAIL_IMMEDIATELY) != SMB2_LOCKFLAG_EXCLUSIVE)
            return SMB_STATUS_INVALID_PARAMETER;

        if(!unlocking && count > 1 && !(flags & SMB2_LOCKFLAG_FAIL_IMMEDIATELY)) return SMB_STATUS_INVALID_PARAMETER;

        if(size && size - 1 > UINT64_MAX - start) return SMB_STATUS_INVALID_LOCK_RANGE;
    }

    for(unsigned i = 0; i < count; i++)
    {
        uint64_t start = get64(e + i * 24), size = get64(e + i * 24 + 8);
        int64_t  done = dos64_lock(o->handle, start, size, unlocking ? DOS64_UNLOCK_RANGE : DOS64_LOCK_RANGE);

        if(done >= 0) continue;

        if(unlocking) return -done == DOS64_E_LOCK_VIOLATION ? SMB_STATUS_RANGE_NOT_LOCKED : status_of(done);

        // The locks this request took go when one of them cannot be had. Nothing waits for a lock: DOS's do not.
        while(i--) dos64_lock(o->handle, get64(e + i * 24), get64(e + i * 24 + 8), DOS64_UNLOCK_RANGE);

        return -done == DOS64_E_LOCK_VIOLATION ? SMB_STATUS_LOCK_NOT_GRANTED : status_of(done);
    }

    put16(x->body, 4);
    put16(x->body + 2, 0);
    *length = 4;
    return SMB_STATUS_SUCCESS;
}

static uint32_t small_answer(call *x, size_t *length)
{
    put16(x->body, 4);
    put16(x->body + 2, 0);
    *length = 4;
    return SMB_STATUS_SUCCESS;
}

static uint32_t logoff(call *x, size_t *length)
{
    if(!x->session) return SMB_STATUS_USER_SESSION_DELETED;

    // Its keys still sign or seal LOGOFF's answer; what follows it is refused.
    close_opens(x->c, x->session->id, 0);
    x->session->valid = false;
    x->ended          = x->session;
    return small_answer(x, length);
}

static uint32_t tree_disconnect(call *x, size_t *length)
{
    if(!x->tree) return SMB_STATUS_NETWORK_NAME_DELETED;

    close_opens(x->c, x->session->id, x->tree->id);
    memset(x->tree, 0, sizeof(*x->tree));
    x->tree = NULL;
    return small_answer(x, length);
}

/// Signing.

static void sign(server_connection *c, const server_session *s, uint8_t *message, size_t length)
{
    uint8_t mac[32];

    put32(message + H_FLAGS, get32(message + H_FLAGS) | SMB2_FLAGS_SIGNED);
    memset(message + H_SIGNATURE, 0, 16);

    if(c->dialect >= SMB2_DIALECT_300)
        smb_aes_cmac(s->signing_key, message, length, mac);
    else
        smb_hmac_sha256(s->signing_key, 16, message, length, mac);

    memcpy(message + H_SIGNATURE, mac, 16);
}

static bool signature_checks(server_connection *c, const server_session *s, const uint8_t *message, size_t length)
{
    static uint8_t copy[SERVER_FRAME_MAX];
    uint8_t        expected[16];

    if(length > sizeof(copy)) return false;

    memcpy(copy, message, length);
    memcpy(expected, message + H_SIGNATURE, 16);
    sign(c, s, copy, length);
    return !memcmp(copy + H_SIGNATURE, expected, 16);
}

/// The dispatcher.

static uint8_t reply[SERVER_FRAME_MAX + 4096];

/** Queues @p length bytes of a frame at @p frame with its four-byte length. */
static void queue(server_connection *c, const uint8_t *frame, size_t length)
{
    if(c->out_length + 4 + length > SERVER_OUT_MAX) return;

    uint8_t *p = c->out + c->out_length;

    p[0] = 0;
    p[1] = (uint8_t)(length >> 16);
    p[2] = (uint8_t)(length >> 8);
    p[3] = (uint8_t)length;
    memcpy(p + 4, frame, length);
    c->out_length += 4 + length;
}

/** Writes an error's body: SMB2's ERROR response. */
static size_t error_body(uint8_t *body)
{
    memset(body, 0, 9);
    put16(body, 9);
    return 9;
}

/** SMB1's NEGOTIATE: a client that offers SMB2 is answered in SMB2 with the wildcard dialect. */
static void smb1_negotiate(server_connection *c, const uint8_t *message, size_t length)
{
    static const char wildcard[] = "SMB 2.???", smb2[] = "SMB 2.002";
    bool              offers = false;

    if(length < 35 || message[4] != 0x72) return;

    for(size_t at = 35; at < length;)
    {
        const char *dialect = (const char *)message + at + 1;
        size_t      n       = 0;

        while(at + 1 + n < length && dialect[n]) n++;

        if(at + 1 + n >= length) break;

        if(message[at] == 2 && (!strcmp(dialect, wildcard) || !strcmp(dialect, smb2))) offers = true;

        at += n + 2;
    }

    if(!offers) return;

    call x = {.c = c, .request = message, .length = length, .body = reply + HEADER, .room = sizeof(reply) - HEADER};

    memset(reply, 0, HEADER);
    memcpy(reply, "\xFESMB", 4);
    put16(reply + 4, HEADER);
    put32(reply + H_FLAGS, SMB2_FLAGS_RESPONSE);
    put16(reply + H_CREDITS, 1);

    size_t n = negotiate_answer(&x, SMB2_DIALECT_ANY, false);

    queue(c, reply, HEADER + n);
}

/// Encryption: SMB 3's transform header (MS-SMB2 2.2.41), whose AES-CCM or AES-GCM tag is its signature.

#define T_SIGNATURE 4
#define T_NONCE     20  ///< Also where what is authenticated starts: the 32 bytes to the header's end.
#define T_SIZE      36
#define T_FLAGS     42
#define T_SESSION   44

/** Decrypts the message of transform header @p m in place: the session whose key did it, or NULL. */
static server_session *unseal(server_connection *c, uint8_t *m, size_t length)
{
    if(!c->cipher || length < SMB2_TRANSFORM_SIZE || get16(m + T_FLAGS) != 1 ||
       get32(m + T_SIZE) != length - SMB2_TRANSFORM_SIZE)
        return NULL;

    server_session *s = session_of(c, get64(m + T_SESSION));
    size_t          n = length - SMB2_TRANSFORM_SIZE;

    if(!s || !s->valid) return NULL;

    bool ok = c->cipher == SMB2_CIPHER_AES128_GCM ? smb_aes_gcm_decrypt(s->decryption_key, m + T_NONCE, m + T_NONCE, 32,
                                                                        m + SMB2_TRANSFORM_SIZE, n, m + T_SIGNATURE)
                                                  : smb_aes_ccm_decrypt(s->decryption_key, m + T_NONCE, m + T_NONCE, 32,
                                                                        m + SMB2_TRANSFORM_SIZE, n, m + T_SIGNATURE);

    return ok ? s : NULL;
}

/** Queues @p length bytes at @p plain encrypted with session @p s's key, behind a transform header. */
static void seal(server_connection *c, const server_session *s, const uint8_t *plain, size_t length)
{
    static uint8_t sealed[SMB2_TRANSFORM_SIZE + SERVER_FRAME_MAX + 4096];
    uint8_t       *data = sealed + SMB2_TRANSFORM_SIZE;

    if(length > sizeof(sealed) - SMB2_TRANSFORM_SIZE) return;

    memset(sealed, 0, SMB2_TRANSFORM_SIZE);
    memcpy(sealed, "\xFDSMB", 4);
    server_random(sealed + T_NONCE, c->cipher == SMB2_CIPHER_AES128_GCM ? 12 : 11);
    put32(sealed + T_SIZE, (uint32_t)length);
    put16(sealed + T_FLAGS, 1);
    put64(sealed + T_SESSION, s->id);
    memcpy(data, plain, length);

    if(c->cipher == SMB2_CIPHER_AES128_GCM)
        smb_aes_gcm_encrypt(s->encryption_key, sealed + T_NONCE, sealed + T_NONCE, 32, data, length,
                            sealed + T_SIGNATURE);
    else
        smb_aes_ccm_encrypt(s->encryption_key, sealed + T_NONCE, sealed + T_NONCE, 32, data, length,
                            sealed + T_SIGNATURE);

    queue(c, sealed, SMB2_TRANSFORM_SIZE + length);
}

void server_message(server_connection *c, uint8_t *message, size_t length)
{
    if(length >= 4 && !memcmp(message, "\xFFSMB", 4))
    {
        smb1_negotiate(c, message, length);
        return;
    }

    // An encrypted message is answered encrypted; one that does not decrypt ends the connection.
    server_session *sealer = NULL;

    if(length >= 4 && !memcmp(message, "\xFDSMB", 4))
    {
        if(!(sealer = unseal(c, message, length)))
        {
            dos64_log("server", "a message that does not decrypt ended its connection");
            c->broken = true;
            return;
        }

        message += SMB2_TRANSFORM_SIZE;
        length -= SMB2_TRANSFORM_SIZE;
    }

    if(length < HEADER || memcmp(message, "\xFESMB", 4)) return;

    size_t          at = 0, out = 0, parts[16], part_count = 0;
    call            x           = {.c = c};
    uint32_t        last_status = SMB_STATUS_SUCCESS;
    server_session *signers[16];

    while(at < length && part_count < 16)
    {
        const uint8_t *request = message + at;
        uint32_t       next    = get32(request + H_NEXT);
        size_t         size    = next ? next : length - at;

        if(size < HEADER || size > length - at || (next && next % 8)) break;

        uint16_t command = get16(request + H_COMMAND);
        uint32_t flags   = get32(request + H_FLAGS);
        bool     related = (flags & SMB2_FLAGS_RELATED) != 0;

        x.request = request;
        x.length  = size;

        // A related request goes on with the previous one's session and tree.
        if(!related)
        {
            x.session      = session_of(c, get64(request + H_SESSION));
            x.tree         = x.session && x.session->valid ? tree_of(x.session, get32(request + H_TREE)) : NULL;
            x.related_file = 0;
        }

        // The answer's header.
        while(out % 8) reply[out++] = 0;

        uint8_t *answer = reply + out;

        memcpy(answer, request, HEADER);
        put32(answer + 8, 0);
        put32(answer + H_FLAGS, SMB2_FLAGS_RESPONSE | (flags & SMB2_FLAGS_RELATED));
        put32(answer + H_NEXT, 0);
        memset(answer + H_SIGNATURE, 0, 16);

        uint16_t asked = get16(request + H_CREDITS);

        put16(answer + H_CREDITS, asked ? (asked > CREDITS_MAX ? CREDITS_MAX : asked) : 1);

        x.body = answer + HEADER;
        x.room = sizeof(reply) - out - HEADER;

        size_t          body   = 0;
        uint32_t        status = SMB_STATUS_SUCCESS;
        server_session *signer = NULL;

        // Once logged on, every request but these must be signed, with the right signature.
        bool needs_session = command != SMB2_NEGOTIATE && command != SMB2_SESSION_SETUP && command != SMB2_ECHO;

        if(needs_session && (!x.session || !x.session->valid))
            status = SMB_STATUS_USER_SESSION_DELETED;
        else if(needs_session && !sealer &&
                (!(flags & SMB2_FLAGS_SIGNED) || !signature_checks(c, x.session, request, size)))
            status = SMB_STATUS_ACCESS_DENIED;
        else if(needs_session && !sealer && (x.session->encrypt || (x.tree && x.tree->encrypt)))
            status = SMB_STATUS_ACCESS_DENIED;
        else if(related && last_status != SMB_STATUS_SUCCESS && command != SMB2_CLOSE)
            status = last_status;
        else
            switch(command)
            {
                case SMB2_NEGOTIATE:
                    status = negotiate(&x, &body);
                    break;
                case SMB2_SESSION_SETUP:
                    status = session_setup(&x, &body, &signer);
                    break;
                case SMB2_LOGOFF:
                    status = logoff(&x, &body);
                    signer = x.ended;
                    break;
                case SMB2_TREE_CONNECT:
                    status = tree_connect(&x, &body);
                    break;
                case SMB2_TREE_DISCONNECT:
                    status = tree_disconnect(&x, &body);
                    break;
                case SMB2_CREATE:
                    status = create(&x, &body);
                    break;
                case SMB2_CLOSE:
                    status = close_file(&x, &body);
                    break;
                case SMB2_FLUSH:
                    status = flush(&x, &body);
                    break;
                case SMB2_READ:
                    status = read_file(&x, &body);
                    break;
                case SMB2_WRITE:
                    status = write_file(&x, &body);
                    break;
                case SMB2_LOCK:
                    status = lock(&x, &body);
                    break;
                case SMB2_ECHO:
                    status = small_answer(&x, &body);
                    break;
                case SMB2_IOCTL:
                    status = ioctl(&x, &body);
                    break;
                case SMB2_CANCEL:
                    // Nothing waits to be cancelled, and CANCEL gets no answer.
                    at += size;
                    continue;
                case SMB2_QUERY_DIRECTORY:
                    status = query_directory(&x, &body);
                    break;
                case SMB2_QUERY_INFO:
                    status = query_info(&x, &body);
                    break;
                case SMB2_SET_INFO:
                    status = set_info(&x, &body);
                    break;
                default:
                    status = SMB_STATUS_NOT_SUPPORTED;
                    break;
            }

        // Errors have ERROR's body, but those that carry data.
        if(status != SMB_STATUS_SUCCESS && status != SMB_STATUS_MORE_PROCESSING_REQUIRED &&
           !(status == SMB_STATUS_BUFFER_OVERFLOW && body))
            body = error_body(x.body);

        put32(answer + 8, status);

        if(command == SMB2_SESSION_SETUP && x.session) put64(answer + H_SESSION, x.session->id);

        if(command == SMB2_TREE_CONNECT && x.tree) put32(answer + H_TREE, x.tree->id);

        // 3.1.1's logon hash takes the answers of the logon's steps but the last.
        if(command == SMB2_NEGOTIATE && status == SMB_STATUS_SUCCESS && c->dialect == SMB2_DIALECT_311)
            smb_preauth_update(c->preauth, answer, HEADER + body);

        if(command == SMB2_SESSION_SETUP && status == SMB_STATUS_MORE_PROCESSING_REQUIRED && x.session &&
           c->dialect == SMB2_DIALECT_311)
            smb_preauth_update(x.session->preauth, answer, HEADER + body);

        // Encrypted answers are not signed: the cipher's tag authenticates them.
        signers[part_count] = sealer   ? NULL
                              : signer ? signer
                                       : (needs_session && x.session && x.session->valid ? x.session : NULL);
        parts[part_count++] = out;
        out += HEADER + body;
        last_status = status;
        at += size;
    }

    if(!part_count) return;

    // Chained answers point at each other, 8-aligned, and each is signed on its own.
    for(size_t i = 0; i < part_count; i++)
    {
        size_t end = i + 1 < part_count ? parts[i + 1] : out;

        if(i + 1 < part_count) put32(reply + parts[i] + H_NEXT, (uint32_t)(parts[i + 1] - parts[i]));

        if(signers[i]) sign(c, signers[i], reply + parts[i], end - parts[i]);
    }

    if(sealer)
        seal(c, sealer, reply, out);
    else
        queue(c, reply, out);

    if(x.ended) memset(x.ended, 0, sizeof(*x.ended));
}