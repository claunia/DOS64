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
 * @file nfs4.c
 * @brief NFSv4.0's and 4.1's COMPOUNDs (RFC 7530, RFC 8881) and their errors as DOS's.
 *
 * A COMPOUND is written as its operations' arguments one after the other, 4.1's begun by SEQUENCE on slot 0 of the
 * client's session; its reply holds each operation's result up to the first that failed, read in the same order. 4.0's
 * open and lock owners count their seqids: an operation that carries one moves it on when the server carried it out,
 * whatever it answered, but for the errors RFC 7530 says leave it (section 9.1.7), and when no reply came, as the
 * server then answers the same seqid again with the reply it kept.
 */

#include "nfs4.h"
#include <base/string.h>
#include <dos64/ifs.h>

#define BAD_REPLY (NFS3_E_RPC + ONCRPC_E_BAD_REPLY)
#define TOO_LARGE (NFS3_E_RPC + ONCRPC_E_TOO_LARGE)

#define CALLBACK_PROGRAM 0x40000000u  ///< A program number of the range for transient ones: nothing serves it.
#define TAG_MAX          1024
#define OPAQUE_MAX       1024  ///< NFS4_OPAQUE_LIMIT.
#define DIRCOUNT         8192  ///< READDIR's bytes of names and cookies in one reply, at most.
#define REQUEST_SLACK    512   ///< What a READ's or WRITE's COMPOUND takes besides its data, at most.

#define OPEN4_NOCREATE 0
#define OPEN4_CREATE   1
#define UNCHECKED4     0
#define GUARDED4       1
#define CLAIM_NULL     0
#define CLAIM_FH       4

#define OPEN4_RESULT_CONFIRM 2

#define OPEN_DELEGATE_NONE     0
#define OPEN_DELEGATE_READ     1
#define OPEN_DELEGATE_WRITE    2
#define OPEN_DELEGATE_NONE_EXT 3

#define WND4_CONTENTION 1
#define WND4_RESOURCE   2

#define READ_LT  1
#define WRITE_LT 2

#define SET_TO_SERVER_TIME4 0
#define SET_TO_CLIENT_TIME4 1

#define SP4_NONE      0
#define SP4_MACH_CRED 1

#define BIT(n) ((uint32_t)1 << ((n) % 32))

/** The attributes of a file NFS.IFS shows, as a bitmap4 of two words. */
static const uint32_t file_attributes[2] = {
    BIT(FATTR4_TYPE) | BIT(FATTR4_SIZE) | BIT(FATTR4_FSID) | BIT(FATTR4_FILEID),
    BIT(FATTR4_MODE) | BIT(FATTR4_NUMLINKS) | BIT(FATTR4_OWNER) | BIT(FATTR4_OWNER_GROUP) | BIT(FATTR4_TIME_ACCESS) |
        BIT(FATTR4_TIME_CREATE) | BIT(FATTR4_TIME_METADATA) | BIT(FATTR4_TIME_MODIFY)};

/** A directory's entries': the same, with the handle and the error that kept the server from reading them. */
static const uint32_t entry_attributes[2] = {
    BIT(FATTR4_TYPE) | BIT(FATTR4_SIZE) | BIT(FATTR4_FSID) | BIT(FATTR4_RDATTR_ERROR) | BIT(FATTR4_FILEHANDLE) |
        BIT(FATTR4_FILEID),
    BIT(FATTR4_MODE) | BIT(FATTR4_NUMLINKS) | BIT(FATTR4_OWNER) | BIT(FATTR4_OWNER_GROUP) | BIT(FATTR4_TIME_ACCESS) |
        BIT(FATTR4_TIME_CREATE) | BIT(FATTR4_TIME_METADATA) | BIT(FATTR4_TIME_MODIFY)};

/** A file system's. */
static const uint32_t fs_attributes[2] = {BIT(FATTR4_LEASE_TIME) | BIT(FATTR4_MAXREAD) | BIT(FATTR4_MAXWRITE),
                                          BIT(FATTR4_SPACE_AVAIL) | BIT(FATTR4_SPACE_FREE) | BIT(FATTR4_SPACE_TOTAL)};

void nfs4_init(nfs4_client *client, oncrpc_client *rpc, uint32_t minor, const nfs4_names *names, const char *id,
               const uint8_t verifier[NFS4_VERIFIER])
{
    base_memset(client, 0, sizeof(*client));
    client->rpc   = rpc;
    client->minor = minor;
    client->names = *names;
    base_memcpy(client->verifier, verifier, NFS4_VERIFIER);
    base_strlcpy(client->id, id, sizeof(client->id));
}

/// Writing a COMPOUND.

typedef struct
{
    nfs4_client *client;
    xdr_writer   w;
    size_t       count_at;  ///< Where the number of operations goes.
    uint32_t     count;
    bool         sequenced;    ///< Begun by SEQUENCE.
    size_t       sequence_at;  ///< Where SEQUENCE's sequence id is.
    uint32_t     status;       ///< The reply's.
    uint32_t     left;         ///< Results not read yet.
} compound;

static void op(compound *k, uint32_t number)
{
    xdr_put_u32(&k->w, number);
    k->count++;
}

/** Begins a COMPOUND: 4.1's begun by SEQUENCE once the session is made, unless @p alone (an operation without it). */
static void begin(nfs4_client *c, compound *k, bool alone)
{
    k->client    = c;
    k->count     = 0;
    k->sequenced = c->minor && c->established && !alone;
    oncrpc_begin(c->rpc, &k->w, NFS4_PROGRAM, NFS4_VERSION, NFS4PROC_COMPOUND);
    xdr_put_string(&k->w, "");
    xdr_put_u32(&k->w, c->minor);
    k->count_at = k->w.at;
    xdr_put_u32(&k->w, 0);

    if(!k->sequenced) return;

    op(k, OP_SEQUENCE);
    xdr_put_fixed(&k->w, c->session, NFS4_SESSIONID);
    k->sequence_at = k->w.at;
    xdr_put_u32(&k->w, c->sequence);
    xdr_put_u32(&k->w, 0);  // slot
    xdr_put_u32(&k->w, 0);  // highest slot
    xdr_put_bool(&k->w, false);
}

/** Writes @p value over what is at @p at, a number written before it was known. */
static void patch_u32(xdr_writer *w, size_t at, uint32_t value)
{
    w->data[at]     = (uint8_t)(value >> 24);
    w->data[at + 1] = (uint8_t)(value >> 16);
    w->data[at + 2] = (uint8_t)(value >> 8);
    w->data[at + 3] = (uint8_t)value;
}

static void put_bitmap(xdr_writer *w, const uint32_t *words, uint32_t count)
{
    while(count && !words[count - 1]) count--;

    xdr_put_u32(w, count);

    for(uint32_t i = 0; i < count; i++) xdr_put_u32(w, words[i]);
}

static void put_fh(compound *k, const nfs3_fh *fh)
{
    op(k, OP_PUTFH);
    xdr_put_opaque(&k->w, fh->data, fh->length <= NFS4_FHSIZE ? fh->length : NFS4_FHSIZE);
}

static void put_getattr(compound *k, const uint32_t words[2])
{
    op(k, OP_GETATTR);
    put_bitmap(&k->w, words, 2);
}

static void put_stateid(xdr_writer *w, const nfs4_stateid *stateid)
{
    static const nfs4_stateid anonymous = {0};

    if(!stateid) stateid = &anonymous;

    xdr_put_u32(w, stateid->seqid);
    xdr_put_fixed(w, stateid->other, NFS4_OTHER);
}

/** An owner of the client's: open_owner4 or lock_owner4. */
static void put_owner(xdr_writer *w, const nfs4_client *c, const nfs4_owner *owner)
{
    xdr_put_u64(w, c->clientid);
    xdr_put_opaque(w, owner->data, owner->length <= NFS4_OWNER_MAX ? owner->length : NFS4_OWNER_MAX);
}

/** 4.0's seqid of @p owner, 4.1's 0, as its servers pass seqids over. */
static uint32_t seqid_of(const nfs4_client *c, const nfs4_owner *owner) { return c->minor ? 0 : owner->seqid; }

static void put_time(xdr_writer *w, const nfs3_time *t)
{
    xdr_put_u64(w, t->seconds);
    xdr_put_u32(w, t->nseconds);
}

static void put_settime(xdr_writer *w, uint32_t how, const nfs3_time *t)
{
    if(how == NFS3_SET_TO_CLIENT_TIME)
    {
        xdr_put_u32(w, SET_TO_CLIENT_TIME4);
        put_time(w, t);
    }
    else
        xdr_put_u32(w, SET_TO_SERVER_TIME4);
}

/** fattr4 of what @p set sets: its size, mode and times, in the order of their numbers. */
static void put_sattr(xdr_writer *w, const nfs3_sattr *set)
{
    uint32_t words[2] = {0, 0};

    if(set->set_size) words[0] |= BIT(FATTR4_SIZE);

    if(set->set_mode) words[1] |= BIT(FATTR4_MODE);

    if(set->set_atime != NFS3_DONT_CHANGE) words[1] |= BIT(FATTR4_TIME_ACCESS_SET);

    if(set->set_mtime != NFS3_DONT_CHANGE) words[1] |= BIT(FATTR4_TIME_MODIFY_SET);

    put_bitmap(w, words, 2);

    size_t length_at = w->at;

    xdr_put_u32(w, 0);

    size_t start = w->at;

    if(set->set_size) xdr_put_u64(w, set->size);

    if(set->set_mode) xdr_put_u32(w, set->mode & 07777);

    if(set->set_atime != NFS3_DONT_CHANGE) put_settime(w, set->set_atime, &set->atime);

    if(set->set_mtime != NFS3_DONT_CHANGE) put_settime(w, set->set_mtime, &set->mtime);

    if(w->failed) return;

    patch_u32(w, length_at, (uint32_t)(w->at - start));
}

/// Reading its reply.

/**
 * The next result, which must be operation @p number's: its status; the COMPOUND's where the reply has no more, as
 * when the server failed before the operation ran.
 */
static uint32_t result(compound *k, xdr_reader *r, uint32_t number)
{
    if(!k->left) return k->status != NFS4_OK ? k->status : BAD_REPLY;

    k->left--;

    uint32_t got    = xdr_get_u32(r);
    uint32_t status = xdr_get_u32(r);

    return r->failed || got != number ? BAD_REPLY : status;
}

/**
 * Sends the COMPOUND and reads its reply's header, and SEQUENCE's result, which moves the slot's sequence on: the
 * COMPOUND's status, with @p r at the first result after SEQUENCE's; SEQUENCE's status where it failed.
 */
static uint32_t send(compound *k, xdr_reader *r)
{
    nfs4_client *c = k->client;

    if(k->w.failed) return TOO_LARGE;

    patch_u32(&k->w, k->count_at, k->count);

    for(int tries = 0;; tries++)
    {
        c->busy           = true;
        oncrpc_status rpc = oncrpc_call(c->rpc, &k->w, r);
        c->busy           = false;

        if(rpc != ONCRPC_OK) return NFS3_E_RPC + rpc;

        uint32_t status = xdr_get_u32(r);
        size_t   tag;

        xdr_get_opaque(r, TAG_MAX, &tag);
        k->status = status;
        k->left   = xdr_get_u32(r);

        if(r->failed) return BAD_REPLY;

        if(!k->sequenced) return status;

        // A reply of an error before SEQUENCE ran (NFS4ERR_MINOR_VERS_MISMATCH, a server's fault) has no result.
        uint32_t sequence = result(k, r, OP_SEQUENCE);

        // A server that failed a COMPOUND without SEQUENCE's result may have counted the slot all the same, and take
        // the next as a retry of it: the next sequence id, and the call sent again, its transaction id a new one.
        if(sequence == NFS4ERR_RETRY_UNCACHED_REP && !tries)
        {
            c->sequence++;
            patch_u32(&k->w, k->sequence_at, c->sequence);
            patch_u32(&k->w, 0, c->rpc->xid);
            continue;
        }

        if(sequence != NFS4_OK) return sequence;

        xdr_skip(r, NFS4_SESSIONID);
        xdr_skip(r, 5 * 4);  // sequence id, slot, highest slot, target highest slot, status flags

        if(r->failed) return BAD_REPLY;

        c->sequence++;
        return status;
    }
}

/** @p status, unless the results after it were cut short; a failure below NFS as it is. */
static uint32_t done(const xdr_reader *r, uint32_t status)
{ return !nfs3_is_rpc_error(status) && r->failed ? BAD_REPLY : status; }

/** Reads the results of the operations before the last that the call cares for, which change nothing: PUTFH's... */
static uint32_t results(compound *k, xdr_reader *r, const uint32_t *numbers, size_t count)
{
    for(size_t i = 0; i < count; i++)
    {
        uint32_t status = result(k, r, numbers[i]);

        if(status != NFS4_OK) return status;
    }

    return NFS4_OK;
}

/** Moves 4.0's seqid of @p owner on after an operation that carried it, answered @p status. */
static void count_seqid(const nfs4_client *c, nfs4_owner *owner, uint32_t status)
{
    if(c->minor || nfs3_is_rpc_error(status)) return;

    switch(status)
    {
        case NFS4ERR_STALE_CLIENTID:
        case NFS4ERR_STALE_STATEID:
        case NFS4ERR_BAD_STATEID:
        case NFS4ERR_BAD_SEQID:
        case NFS4ERR_BADXDR:
        case NFS4ERR_RESOURCE:
        case NFS4ERR_NOFILEHANDLE:
        case NFS4ERR_MOVED:
            return;
        default:
            owner->seqid++;
    }
}

static void get_stateid(xdr_reader *r, nfs4_stateid *stateid)
{
    stateid->seqid = xdr_get_u32(r);
    xdr_get_fixed(r, stateid->other, NFS4_OTHER);
}

static bool get_fh(xdr_reader *r, nfs3_fh *fh)
{
    size_t         length;
    const uint8_t *data = xdr_get_opaque(r, NFS4_FHSIZE, &length);

    fh->length = 0;

    if(r->failed) return false;

    base_memcpy(fh->data, data, length);
    fh->length = (uint32_t)length;
    return true;
}

/** change_info4, passed over. */
static void skip_change_info(xdr_reader *r)
{
    xdr_get_bool(r);
    xdr_skip(r, 16);
}

static void skip_bitmap(xdr_reader *r)
{
    uint32_t count = xdr_get_u32(r);

    if(count > 64)
    {
        r->failed = true;
        return;
    }

    xdr_skip(r, count * 4);
}

/** nfstime4, as nfstime3: seconds before 1970 as 0, after 2106 as the last of them. */
static void get_time(xdr_reader *r, nfs3_time *t)
{
    int64_t seconds = (int64_t)xdr_get_u64(r);

    t->nseconds = xdr_get_u32(r);
    t->seconds  = seconds < 0 ? 0 : seconds > 0xFFFFFFFFll ? 0xFFFFFFFFu : (uint32_t)seconds;
}

/** What one fattr4 gave besides a file's attributes. */
typedef struct
{
    nfs3_fh      *fh;            ///< FATTR4_FILEHANDLE's, where asked.
    uint32_t      rdattr_error;  ///< FATTR4_RDATTR_ERROR's.
    nfs4_fs_info *fs;            ///< The file system's, where asked.
} fattr_extra;

/**
 * Reads a fattr4 into @p attr (which may be NULL): each attribute the bitmap has, in the order of their numbers.
 * One this client does not know fails the reader, as its length is not written: servers send only those asked.
 */
static void get_fattr(xdr_reader *r, const nfs4_names *names, nfs3_fattr *attr, fattr_extra *extra)
{
    uint32_t   words[3] = {0, 0, 0};
    uint32_t   count    = xdr_get_u32(r);
    nfs3_fattr scratch;

    if(!attr) attr = &scratch;

    base_memset(attr, 0, sizeof(*attr));

    if(count > 64)
    {
        r->failed = true;
        return;
    }

    for(uint32_t i = 0; i < count; i++)
    {
        uint32_t word = xdr_get_u32(r);

        if(i < 3)
            words[i] = word;
        else if(word)
            r->failed = true;
    }

    size_t         length;
    const uint8_t *values = xdr_get_opaque(r, 65536, &length);
    xdr_reader     v;

    if(r->failed) return;

    xdr_reader_init(&v, values, length);

    for(uint32_t bit = 0; bit < 96 && !v.failed; bit++)
    {
        if(!(words[bit / 32] & BIT(bit))) continue;

        char name[NFS3_NAME_MAX + 1];

        switch(bit)
        {
            case FATTR4_SUPPORTED_ATTRS:
                skip_bitmap(&v);
                break;
            case FATTR4_TYPE:
                attr->type = xdr_get_u32(&v);
                break;
            case FATTR4_CHANGE:
                xdr_get_u64(&v);
                break;
            case FATTR4_SIZE:
                attr->size = xdr_get_u64(&v);
                break;
            case FATTR4_FSID:
            {
                uint64_t major = xdr_get_u64(&v), minor = xdr_get_u64(&v);

                attr->fsid = major ^ (minor << 32 | minor >> 32);
                break;
            }
            case FATTR4_LEASE_TIME:
            {
                uint32_t lease = xdr_get_u32(&v);

                if(extra && extra->fs) extra->fs->lease_time = lease;

                break;
            }
            case FATTR4_RDATTR_ERROR:
            {
                uint32_t error = xdr_get_u32(&v);

                if(extra) extra->rdattr_error = error;

                break;
            }
            case FATTR4_FILEHANDLE:
            {
                nfs3_fh fh;

                if(get_fh(&v, &fh) && extra && extra->fh) *extra->fh = fh;

                break;
            }
            case FATTR4_FILEID:
                attr->fileid = xdr_get_u64(&v);
                break;
            case FATTR4_MAXREAD:
            case FATTR4_MAXWRITE:
            {
                uint64_t most = xdr_get_u64(&v);

                if(extra && extra->fs) *(bit == FATTR4_MAXREAD ? &extra->fs->max_read : &extra->fs->max_write) = most;

                break;
            }
            case FATTR4_MODE:
                attr->mode = xdr_get_u32(&v) & 07777;
                break;
            case FATTR4_NUMLINKS:
                attr->nlink = xdr_get_u32(&v);
                break;
            case FATTR4_OWNER:
            case FATTR4_OWNER_GROUP:
                xdr_get_string(&v, name, sizeof(name));
                *(bit == FATTR4_OWNER ? &attr->uid : &attr->gid) = nfs4_id_of(names, name, bit == FATTR4_OWNER_GROUP);
                break;
            case FATTR4_SPACE_AVAIL:
            case FATTR4_SPACE_FREE:
            case FATTR4_SPACE_TOTAL:
            {
                uint64_t bytes = xdr_get_u64(&v);

                if(extra && extra->fs)
                    *(bit == FATTR4_SPACE_AVAIL  ? &extra->fs->space_avail
                      : bit == FATTR4_SPACE_FREE ? &extra->fs->space_free
                                                 : &extra->fs->space_total) = bytes;

                break;
            }
            case FATTR4_SPACE_USED:
                attr->used = xdr_get_u64(&v);
                break;
            case FATTR4_TIME_ACCESS:
                get_time(&v, &attr->atime);
                break;
            case FATTR4_TIME_CREATE:
                get_time(&v, &attr->create);
                attr->has_create = true;
                break;
            case FATTR4_TIME_METADATA:
                get_time(&v, &attr->ctime);
                break;
            case FATTR4_TIME_MODIFY:
                get_time(&v, &attr->mtime);
                break;
            default:
                v.failed = true;
                break;
        }
    }

    if(v.failed) r->failed = true;

    // A type outside those NFSv3 has (named attributes) reads as attributes left out.
    if(attr->type > NF4FIFO) attr->type = NFS3_NONE;
}

/// The client.

uint32_t nfs4_null(oncrpc_client *rpc)
{
    xdr_writer w;
    xdr_reader r;

    oncrpc_begin(rpc, &w, NFS4_PROGRAM, NFS4_VERSION, NFS4PROC_NULL);

    oncrpc_status status = oncrpc_call(rpc, &w, &r);

    return status == ONCRPC_OK ? NFS4_OK : NFS3_E_RPC + status;
}

static uint32_t establish_40(nfs4_client *c)
{
    compound   k;
    xdr_reader r;
    uint8_t    confirm[NFS4_VERIFIER];

    begin(c, &k, true);
    op(&k, OP_SETCLIENTID);
    xdr_put_fixed(&k.w, c->verifier, NFS4_VERIFIER);
    xdr_put_string(&k.w, c->id);
    // A callback that reaches nothing, so that the server gives no delegation.
    xdr_put_u32(&k.w, CALLBACK_PROGRAM);
    xdr_put_string(&k.w, "tcp");
    xdr_put_string(&k.w, "0.0.0.0.0.0");
    xdr_put_u32(&k.w, 0);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = result(&k, &r, OP_SETCLIENTID)) != NFS4_OK) return done(&r, status);

    c->clientid = xdr_get_u64(&r);
    xdr_get_fixed(&r, confirm, NFS4_VERIFIER);

    if(r.failed) return BAD_REPLY;

    begin(c, &k, true);
    op(&k, OP_SETCLIENTID_CONFIRM);
    xdr_put_u64(&k.w, c->clientid);
    xdr_put_fixed(&k.w, confirm, NFS4_VERIFIER);
    status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    status = done(&r, result(&k, &r, OP_SETCLIENTID_CONFIRM));

    if(status == NFS4_OK) c->established = true;

    return status;
}

static void put_channel(xdr_writer *w, uint32_t request, uint32_t response, uint32_t cached, uint32_t operations)
{
    xdr_put_u32(w, 0);  // header padding
    xdr_put_u32(w, request);
    xdr_put_u32(w, response);
    xdr_put_u32(w, cached);
    xdr_put_u32(w, operations);
    xdr_put_u32(w, 1);  // one slot: one request at a time
    xdr_put_u32(w, 0);  // no RDMA
}

static void get_channel(xdr_reader *r, uint32_t *request, uint32_t *response, uint32_t *operations)
{
    xdr_get_u32(r);
    *request  = xdr_get_u32(r);
    *response = xdr_get_u32(r);
    xdr_get_u32(r);
    *operations = xdr_get_u32(r);
    xdr_get_u32(r);

    uint32_t rdma = xdr_get_u32(r);

    if(rdma > 1)
        r->failed = true;
    else
        xdr_skip(r, rdma * 4);
}

static uint32_t establish_41(nfs4_client *c)
{
    compound   k;
    xdr_reader r;
    size_t     length;

    begin(c, &k, true);
    op(&k, OP_EXCHANGE_ID);
    xdr_put_fixed(&k.w, c->verifier, NFS4_VERIFIER);
    xdr_put_string(&k.w, c->id);
    xdr_put_u32(&k.w, 0);         // flags
    xdr_put_u32(&k.w, SP4_NONE);  // no state protection
    xdr_put_u32(&k.w, 0);         // no implementation id

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = result(&k, &r, OP_EXCHANGE_ID)) != NFS4_OK) return done(&r, status);

    c->clientid       = xdr_get_u64(&r);
    uint32_t sequence = xdr_get_u32(&r);

    xdr_get_u32(&r);  // flags

    uint32_t protect = xdr_get_u32(&r);

    if(protect == SP4_MACH_CRED)
    {
        skip_bitmap(&r);
        skip_bitmap(&r);
    }
    else if(protect != SP4_NONE)
        return BAD_REPLY;

    xdr_get_u64(&r);                          // server owner's minor id
    xdr_get_opaque(&r, OPAQUE_MAX, &length);  // its major id
    xdr_get_opaque(&r, OPAQUE_MAX, &length);  // the server's scope

    if(r.failed) return BAD_REPLY;

    // The server's implementation id is passed over: the reply ends with it.

    begin(c, &k, true);
    op(&k, OP_CREATE_SESSION);
    xdr_put_u64(&k.w, c->clientid);
    xdr_put_u32(&k.w, sequence);
    xdr_put_u32(&k.w, 0);  // not persistent, no back channel
    put_channel(&k.w, (uint32_t)(c->rpc->send_size - 4), (uint32_t)c->rpc->receive_size, 4096, 32);
    put_channel(&k.w, 4096, 4096, 0, 2);
    xdr_put_u32(&k.w, CALLBACK_PROGRAM);
    xdr_put_u32(&k.w, 1);  // one callback security: AUTH_NONE, for the back channel there is not
    xdr_put_u32(&k.w, ONCRPC_AUTH_NONE);
    status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = result(&k, &r, OP_CREATE_SESSION)) != NFS4_OK) return done(&r, status);

    uint32_t back_request, back_response, back_operations;

    xdr_get_fixed(&r, c->session, NFS4_SESSIONID);
    xdr_get_u32(&r);  // the sequence
    xdr_get_u32(&r);  // flags
    get_channel(&r, &c->max_request, &c->max_response, &c->max_operations);
    get_channel(&r, &back_request, &back_response, &back_operations);

    if(r.failed) return BAD_REPLY;

    c->sequence    = 1;
    c->established = true;

    // No state is reclaimed: a client that restarted has none to.
    begin(c, &k, false);
    op(&k, OP_RECLAIM_COMPLETE);
    xdr_put_bool(&k.w, false);
    status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    status = done(&r, result(&k, &r, OP_RECLAIM_COMPLETE));
    return status == NFS4ERR_COMPLETE_ALREADY ? NFS4_OK : status;
}

uint32_t nfs4_establish(nfs4_client *client)
{
    client->established    = false;
    client->max_request    = 0;
    client->max_response   = 0;
    client->max_operations = 0;
    return client->minor ? establish_41(client) : establish_40(client);
}

uint32_t nfs4_release(nfs4_client *client)
{
    compound   k;
    xdr_reader r;

    if(!client->minor || !client->established) return NFS4_OK;

    client->established = false;
    begin(client, &k, true);
    op(&k, OP_DESTROY_SESSION);
    xdr_put_fixed(&k.w, client->session, NFS4_SESSIONID);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = done(&r, result(&k, &r, OP_DESTROY_SESSION))) != NFS4_OK) return status;

    begin(client, &k, true);
    op(&k, OP_DESTROY_CLIENTID);
    xdr_put_u64(&k.w, client->clientid);

    if(nfs3_is_rpc_error(status = send(&k, &r))) return status;

    return done(&r, result(&k, &r, OP_DESTROY_CLIENTID));
}

uint32_t nfs4_renew(nfs4_client *client)
{
    compound   k;
    xdr_reader r;

    begin(client, &k, false);

    if(!client->minor)
    {
        op(&k, OP_RENEW);
        xdr_put_u64(&k.w, client->clientid);
    }

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status) || client->minor) return status;

    return done(&r, result(&k, &r, OP_RENEW));
}

bool nfs4_lost_client(uint32_t status)
{
    switch(status)
    {
        case NFS4ERR_STALE_CLIENTID:
        case NFS4ERR_EXPIRED:
        case NFS4ERR_BADSESSION:
        case NFS4ERR_DEADSESSION:
            return true;
        default:
            return false;
    }
}

/** Reads GETFH's and GETATTR's results into @p fh and @p attr. */
static uint32_t get_fh_and_attr(nfs4_client *c, compound *k, xdr_reader *r, nfs3_fh *fh, nfs3_fattr *attr)
{
    uint32_t status = result(k, r, OP_GETFH);

    if(status != NFS4_OK) return done(r, status);

    if(!get_fh(r, fh)) return BAD_REPLY;

    if((status = result(k, r, OP_GETATTR)) != NFS4_OK) return done(r, status);

    get_fattr(r, &c->names, attr, NULL);
    return done(r, NFS4_OK);
}

uint32_t nfs4_lookup_path(nfs4_client *client, const char *path, nfs3_fh *fh, nfs3_fattr *attr)
{
    compound   k;
    xdr_reader r;
    uint32_t   names = 0;

    begin(client, &k, false);
    op(&k, OP_PUTROOTFH);

    for(const char *at = path; *at;)
    {
        while(*at == '/') at++;

        if(!*at) break;

        const char *end = at;

        while(*end && *end != '/') end++;

        op(&k, OP_LOOKUP);
        xdr_put_opaque(&k.w, at, (size_t)(end - at));
        names++;
        at = end;
    }

    op(&k, OP_GETFH);
    put_getattr(&k, file_attributes);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = result(&k, &r, OP_PUTROOTFH)) != NFS4_OK) return done(&r, status);

    for(uint32_t i = 0; i < names; i++)
        if((status = result(&k, &r, OP_LOOKUP)) != NFS4_OK) return done(&r, status);

    return get_fh_and_attr(client, &k, &r, fh, attr);
}

uint32_t nfs4_getattr(nfs4_client *client, const nfs3_fh *fh, nfs3_fattr *attr)
{
    compound   k;
    xdr_reader r;

    begin(client, &k, false);
    put_fh(&k, fh);
    put_getattr(&k, file_attributes);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = results(&k, &r, (const uint32_t[]){OP_PUTFH, OP_GETATTR}, 2)) != NFS4_OK) return done(&r, status);

    get_fattr(&r, &client->names, attr, NULL);
    return done(&r, NFS4_OK);
}

uint32_t nfs4_fs_info_of(nfs4_client *client, const nfs3_fh *fh, nfs4_fs_info *info)
{
    compound   k;
    xdr_reader r;

    base_memset(info, 0, sizeof(*info));
    begin(client, &k, false);
    put_fh(&k, fh);
    put_getattr(&k, fs_attributes);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = results(&k, &r, (const uint32_t[]){OP_PUTFH, OP_GETATTR}, 2)) != NFS4_OK) return done(&r, status);

    fattr_extra extra = {NULL, 0, info};

    get_fattr(&r, &client->names, NULL, &extra);
    return done(&r, NFS4_OK);
}

uint32_t nfs4_lookup(nfs4_client *client, const nfs3_fh *dir, const char *name, nfs3_fh *fh, nfs3_fattr *attr)
{
    compound   k;
    xdr_reader r;

    begin(client, &k, false);
    put_fh(&k, dir);
    op(&k, OP_LOOKUP);
    xdr_put_string(&k.w, name);
    op(&k, OP_GETFH);
    put_getattr(&k, file_attributes);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = results(&k, &r, (const uint32_t[]){OP_PUTFH, OP_LOOKUP}, 2)) != NFS4_OK) return done(&r, status);

    return get_fh_and_attr(client, &k, &r, fh, attr);
}

uint32_t nfs4_readlink(nfs4_client *client, const nfs3_fh *fh, char *target, size_t size)
{
    compound   k;
    xdr_reader r;

    target[0] = '\0';
    begin(client, &k, false);
    put_fh(&k, fh);
    op(&k, OP_READLINK);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = results(&k, &r, (const uint32_t[]){OP_PUTFH, OP_READLINK}, 2)) != NFS4_OK) return done(&r, status);

    xdr_get_string(&r, target, size);
    return done(&r, NFS4_OK);
}

uint32_t nfs4_readdir(nfs4_client *client, const nfs3_fh *dir, nfs3_readdir_state *state, uint32_t count,
                      nfs3_entry_fn fn, void *context)
{
    compound   k;
    xdr_reader r;

    begin(client, &k, false);
    put_fh(&k, dir);
    op(&k, OP_READDIR);
    xdr_put_u64(&k.w, state->cookie);
    xdr_put_fixed(&k.w, state->verifier, NFS3_COOKIEVERF);
    xdr_put_u32(&k.w, count < DIRCOUNT ? count : DIRCOUNT);
    xdr_put_u32(&k.w, count);
    put_bitmap(&k.w, entry_attributes, 2);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = results(&k, &r, (const uint32_t[]){OP_PUTFH, OP_READDIR}, 2)) != NFS4_OK) return done(&r, status);

    xdr_get_fixed(&r, state->verifier, NFS3_COOKIEVERF);
    base_memset(&state->dir_attr, 0, sizeof(state->dir_attr));

    nfs3_entry  scratch;
    nfs3_entry *entry = &scratch;
    bool        more  = true;
    uint32_t    read  = 0;

    while(!r.failed && xdr_get_bool(&r))
    {
        size_t         length;
        uint64_t       cookie = xdr_get_u64(&r);
        const uint8_t *name   = xdr_get_opaque(&r, OPAQUE_MAX, &length);
        fattr_extra    extra  = {&entry->fh, 0, NULL};

        entry->fh.length = 0;
        get_fattr(&r, &client->names, &entry->attr, &extra);

        if(r.failed) break;

        state->cookie = cookie;
        read++;

        // A name too long for any DOS program, or that holds a NUL, is passed over.
        if(!more || length > NFS3_NAME_MAX || base_memchr(name, 0, length)) continue;

        base_memcpy(entry->name, name, length);
        entry->name[length] = '\0';
        entry->cookie       = cookie;
        entry->fileid       = entry->attr.fileid;

        if(extra.rdattr_error)
        {
            entry->attr.type = NFS3_NONE;
            entry->fh.length = 0;
        }

        more = fn(context, entry);
    }

    state->eof = xdr_get_bool(&r);

    if(r.failed) return BAD_REPLY;

    // A reply that holds no entry and does not end the directory would be asked for again for ever.
    if(!read && !state->eof) return NFS3ERR_TOOSMALL;

    return NFS4_OK;
}

/** Returns a delegation the server gave although the client offered no callback. */
static void return_delegation(nfs4_client *c, const nfs3_fh *fh, const nfs4_stateid *stateid)
{
    compound   k;
    xdr_reader r;

    begin(c, &k, false);
    put_fh(&k, fh);
    op(&k, OP_DELEGRETURN);
    put_stateid(&k.w, stateid);
    send(&k, &r);
}

/** nfsace4, passed over. */
static void skip_ace(xdr_reader *r)
{
    size_t length;

    xdr_skip(r, 12);
    xdr_get_opaque(r, OPAQUE_MAX, &length);
}

/** open_delegation4: whether there is one to return, its stateid in @p stateid. */
static bool get_delegation(xdr_reader *r, nfs4_stateid *stateid)
{
    switch(xdr_get_u32(r))
    {
        case OPEN_DELEGATE_NONE:
            return false;
        case OPEN_DELEGATE_READ:
            get_stateid(r, stateid);
            xdr_get_bool(r);
            skip_ace(r);
            return !r->failed;
        case OPEN_DELEGATE_WRITE:
            get_stateid(r, stateid);
            xdr_get_bool(r);
            xdr_get_u32(r);
            xdr_skip(r, 8);  // a size limit, or a number of blocks of some bytes
            skip_ace(r);
            return !r->failed;
        case OPEN_DELEGATE_NONE_EXT:
        {
            uint32_t why = xdr_get_u32(r);

            if(why == WND4_CONTENTION || why == WND4_RESOURCE) xdr_get_bool(r);

            return false;
        }
        default:
            r->failed = true;
            return false;
    }
}

uint32_t nfs4_open(nfs4_client *client, const nfs4_open_args *args, nfs4_open_result *result_out)
{
    compound   k;
    xdr_reader r;
    bool       by_handle = !args->dir;

    base_memset(result_out, 0, sizeof(*result_out));

    // 4.0 opens only by name.
    if(by_handle && !client->minor) return NFS3ERR_NOTSUPP;

    begin(client, &k, false);
    put_fh(&k, by_handle ? args->fh : args->dir);
    op(&k, OP_OPEN);
    xdr_put_u32(&k.w, seqid_of(client, args->owner));
    xdr_put_u32(&k.w, args->access | (client->minor ? OPEN4_SHARE_ACCESS_WANT_NO_DELEG : 0));
    xdr_put_u32(&k.w, args->deny);
    put_owner(&k.w, client, args->owner);

    if(args->create == NFS4_OPEN_EXISTING)
        xdr_put_u32(&k.w, OPEN4_NOCREATE);
    else
    {
        nfs3_sattr mode = {.set_mode = true, .mode = args->mode};

        xdr_put_u32(&k.w, OPEN4_CREATE);
        xdr_put_u32(&k.w, args->create == NFS4_OPEN_GUARDED ? GUARDED4 : UNCHECKED4);
        put_sattr(&k.w, &mode);
    }

    if(by_handle)
        xdr_put_u32(&k.w, CLAIM_FH);
    else
    {
        xdr_put_u32(&k.w, CLAIM_NULL);
        xdr_put_string(&k.w, args->name);
    }

    op(&k, OP_GETFH);
    put_getattr(&k, file_attributes);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = result(&k, &r, OP_PUTFH)) != NFS4_OK) return done(&r, status);

    status = done(&r, result(&k, &r, OP_OPEN));
    count_seqid(client, args->owner, status);

    if(status != NFS4_OK) return status;

    nfs4_stateid delegation;

    get_stateid(&r, &result_out->stateid);
    skip_change_info(&r);

    uint32_t flags = xdr_get_u32(&r);

    skip_bitmap(&r);

    bool delegated = get_delegation(&r, &delegation);

    if(r.failed) return BAD_REPLY;

    if((status = get_fh_and_attr(client, &k, &r, &result_out->fh, &result_out->attr)) != NFS4_OK) return status;

    if(delegated) return_delegation(client, &result_out->fh, &delegation);

    if(!(flags & OPEN4_RESULT_CONFIRM) || client->minor) return NFS4_OK;

    // 4.0's first open of an owner is confirmed, which proves the owner's seqid the server now keeps.
    begin(client, &k, false);
    put_fh(&k, &result_out->fh);
    op(&k, OP_OPEN_CONFIRM);
    put_stateid(&k.w, &result_out->stateid);
    xdr_put_u32(&k.w, args->owner->seqid);

    if(nfs3_is_rpc_error(status = send(&k, &r))) return status;

    if((status = result(&k, &r, OP_PUTFH)) != NFS4_OK) return done(&r, status);

    status = done(&r, result(&k, &r, OP_OPEN_CONFIRM));
    count_seqid(client, args->owner, status);

    if(status != NFS4_OK) return status;

    get_stateid(&r, &result_out->stateid);
    return done(&r, NFS4_OK);
}

uint32_t nfs4_close(nfs4_client *client, const nfs3_fh *fh, nfs4_owner *owner, nfs4_stateid *stateid)
{
    compound   k;
    xdr_reader r;

    begin(client, &k, false);
    put_fh(&k, fh);
    op(&k, OP_CLOSE);
    xdr_put_u32(&k.w, seqid_of(client, owner));
    put_stateid(&k.w, stateid);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = result(&k, &r, OP_PUTFH)) != NFS4_OK) return done(&r, status);

    status = done(&r, result(&k, &r, OP_CLOSE));
    count_seqid(client, owner, status);

    if(status == NFS4_OK) get_stateid(&r, stateid);

    return done(&r, status);
}

uint32_t nfs4_read(nfs4_client *client, const nfs3_fh *fh, const nfs4_stateid *stateid, uint64_t offset, uint32_t count,
                   void *data, uint32_t *got, bool *eof)
{
    compound   k;
    xdr_reader r;

    *got = 0;
    *eof = false;
    begin(client, &k, false);
    put_fh(&k, fh);
    op(&k, OP_READ);
    put_stateid(&k.w, stateid);
    xdr_put_u64(&k.w, offset);
    xdr_put_u32(&k.w, count);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = results(&k, &r, (const uint32_t[]){OP_PUTFH, OP_READ}, 2)) != NFS4_OK) return done(&r, status);

    size_t         length;
    bool           end   = xdr_get_bool(&r);
    const uint8_t *bytes = xdr_get_opaque(&r, count, &length);

    if(r.failed) return BAD_REPLY;

    base_memcpy(data, bytes, length);
    *got = (uint32_t)length;
    *eof = end;
    return NFS4_OK;
}

uint32_t nfs4_write(nfs4_client *client, const nfs3_fh *fh, const nfs4_stateid *stateid, uint64_t offset,
                    const void *data, uint32_t count, uint32_t stable, uint32_t *written, uint32_t *committed,
                    uint8_t verifier[NFS3_WRITEVERF])
{
    compound   k;
    xdr_reader r;

    *written   = 0;
    *committed = NFS4_UNSTABLE;
    base_memset(verifier, 0, NFS3_WRITEVERF);
    begin(client, &k, false);
    put_fh(&k, fh);
    op(&k, OP_WRITE);
    put_stateid(&k.w, stateid);
    xdr_put_u64(&k.w, offset);
    xdr_put_u32(&k.w, stable);
    xdr_put_opaque(&k.w, data, count);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = results(&k, &r, (const uint32_t[]){OP_PUTFH, OP_WRITE}, 2)) != NFS4_OK) return done(&r, status);

    *written   = xdr_get_u32(&r);
    *committed = xdr_get_u32(&r);
    xdr_get_fixed(&r, verifier, NFS3_WRITEVERF);

    if(!r.failed && *written > count) r.failed = true;

    return done(&r, NFS4_OK);
}

uint32_t nfs4_commit(nfs4_client *client, const nfs3_fh *fh, uint64_t offset, uint32_t count,
                     uint8_t verifier[NFS3_WRITEVERF])
{
    compound   k;
    xdr_reader r;

    base_memset(verifier, 0, NFS3_WRITEVERF);
    begin(client, &k, false);
    put_fh(&k, fh);
    op(&k, OP_COMMIT);
    xdr_put_u64(&k.w, offset);
    xdr_put_u32(&k.w, count);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = results(&k, &r, (const uint32_t[]){OP_PUTFH, OP_COMMIT}, 2)) != NFS4_OK) return done(&r, status);

    xdr_get_fixed(&r, verifier, NFS3_WRITEVERF);
    return done(&r, NFS4_OK);
}

uint32_t nfs4_mkdir(nfs4_client *client, const nfs3_fh *dir, const char *name, uint32_t mode, nfs3_fh *fh,
                    nfs3_fattr *attr)
{
    compound   k;
    xdr_reader r;
    nfs3_sattr set = {.set_mode = true, .mode = mode};

    begin(client, &k, false);
    put_fh(&k, dir);
    op(&k, OP_CREATE);
    xdr_put_u32(&k.w, NF4DIR);
    xdr_put_string(&k.w, name);
    put_sattr(&k.w, &set);
    op(&k, OP_GETFH);
    put_getattr(&k, file_attributes);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = results(&k, &r, (const uint32_t[]){OP_PUTFH, OP_CREATE}, 2)) != NFS4_OK) return done(&r, status);

    skip_change_info(&r);
    skip_bitmap(&r);

    if(r.failed) return BAD_REPLY;

    return get_fh_and_attr(client, &k, &r, fh, attr);
}

uint32_t nfs4_remove(nfs4_client *client, const nfs3_fh *dir, const char *name)
{
    compound   k;
    xdr_reader r;

    begin(client, &k, false);
    put_fh(&k, dir);
    op(&k, OP_REMOVE);
    xdr_put_string(&k.w, name);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = results(&k, &r, (const uint32_t[]){OP_PUTFH, OP_REMOVE}, 2)) != NFS4_OK) return done(&r, status);

    skip_change_info(&r);
    return done(&r, NFS4_OK);
}

uint32_t nfs4_rename(nfs4_client *client, const nfs3_fh *from, const char *from_name, const nfs3_fh *to,
                     const char *to_name)
{
    compound   k;
    xdr_reader r;

    begin(client, &k, false);
    put_fh(&k, from);
    op(&k, OP_SAVEFH);
    put_fh(&k, to);
    op(&k, OP_RENAME);
    xdr_put_string(&k.w, from_name);
    xdr_put_string(&k.w, to_name);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = results(&k, &r, (const uint32_t[]){OP_PUTFH, OP_SAVEFH, OP_PUTFH, OP_RENAME}, 4)) != NFS4_OK)
        return done(&r, status);

    skip_change_info(&r);
    skip_change_info(&r);
    return done(&r, NFS4_OK);
}

uint32_t nfs4_setattr(nfs4_client *client, const nfs3_fh *fh, const nfs4_stateid *stateid, const nfs3_sattr *set)
{
    compound   k;
    xdr_reader r;

    begin(client, &k, false);
    put_fh(&k, fh);
    op(&k, OP_SETATTR);
    put_stateid(&k.w, stateid);
    put_sattr(&k.w, set);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = result(&k, &r, OP_PUTFH)) != NFS4_OK) return done(&r, status);

    // SETATTR's result has the attributes it set whether or not it failed.
    status = result(&k, &r, OP_SETATTR);
    skip_bitmap(&r);
    return done(&r, status);
}

/** LOCK4denied, into @p denied where given. */
static void get_denied(xdr_reader *r, nfs4_denied *denied)
{
    size_t   length;
    uint64_t offset = xdr_get_u64(r), size = xdr_get_u64(r);
    uint32_t type = xdr_get_u32(r);

    xdr_get_u64(r);
    xdr_get_opaque(r, OPAQUE_MAX, &length);

    if(denied) *denied = (nfs4_denied){offset, size, type == WRITE_LT || type == WRITE_LT + 2};
}

uint32_t nfs4_lock(nfs4_client *client, const nfs3_fh *fh, nfs4_lock_state *lock, nfs4_owner *open_owner,
                   const nfs4_stateid *open_stateid, bool exclusive, uint64_t offset, uint64_t length,
                   nfs4_denied *denied)
{
    compound   k;
    xdr_reader r;
    bool       first = !lock->has_state;

    begin(client, &k, false);
    put_fh(&k, fh);
    op(&k, OP_LOCK);
    xdr_put_u32(&k.w, exclusive ? WRITE_LT : READ_LT);
    xdr_put_bool(&k.w, false);  // not reclaimed
    xdr_put_u64(&k.w, offset);
    xdr_put_u64(&k.w, length);
    xdr_put_bool(&k.w, first);

    if(first)
    {
        // The lock owner's first lock on the file, through an open: its seqid starts at 0.
        xdr_put_u32(&k.w, seqid_of(client, open_owner));
        put_stateid(&k.w, open_stateid);
        xdr_put_u32(&k.w, 0);
        put_owner(&k.w, client, &lock->owner);
    }
    else
    {
        put_stateid(&k.w, &lock->stateid);
        xdr_put_u32(&k.w, seqid_of(client, &lock->owner));
    }

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = result(&k, &r, OP_PUTFH)) != NFS4_OK) return done(&r, status);

    status = done(&r, result(&k, &r, OP_LOCK));

    if(first)
    {
        count_seqid(client, open_owner, status);

        // 4.0's servers may keep a lock owner whose first lock they refused, with its seqid: the next is a new one.
        if(status != NFS4_OK && !client->minor && lock->owner.length) lock->owner.data[lock->owner.length - 1]++;
    }
    else
        count_seqid(client, &lock->owner, status);

    if(status == NFS4ERR_DENIED)
    {
        get_denied(&r, denied);
        return done(&r, status);
    }

    if(status != NFS4_OK) return status;

    get_stateid(&r, &lock->stateid);

    if(r.failed) return BAD_REPLY;

    if(first)
    {
        lock->has_state   = true;
        lock->owner.seqid = 1;
    }

    return NFS4_OK;
}

uint32_t nfs4_locku(nfs4_client *client, const nfs3_fh *fh, nfs4_lock_state *lock, uint64_t offset, uint64_t length)
{
    compound   k;
    xdr_reader r;

    if(!lock->has_state) return NFS4ERR_BAD_STATEID;

    begin(client, &k, false);
    put_fh(&k, fh);
    op(&k, OP_LOCKU);
    xdr_put_u32(&k.w, WRITE_LT);
    xdr_put_u32(&k.w, seqid_of(client, &lock->owner));
    put_stateid(&k.w, &lock->stateid);
    xdr_put_u64(&k.w, offset);
    xdr_put_u64(&k.w, length);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = result(&k, &r, OP_PUTFH)) != NFS4_OK) return done(&r, status);

    status = done(&r, result(&k, &r, OP_LOCKU));
    count_seqid(client, &lock->owner, status);

    if(status == NFS4_OK) get_stateid(&r, &lock->stateid);

    return done(&r, status);
}

uint32_t nfs4_lockt(nfs4_client *client, const nfs3_fh *fh, const nfs4_owner *owner, bool exclusive, uint64_t offset,
                    uint64_t length, nfs4_denied *denied)
{
    compound   k;
    xdr_reader r;

    begin(client, &k, false);
    put_fh(&k, fh);
    op(&k, OP_LOCKT);
    xdr_put_u32(&k.w, exclusive ? WRITE_LT : READ_LT);
    xdr_put_u64(&k.w, offset);
    xdr_put_u64(&k.w, length);
    put_owner(&k.w, client, owner);

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if((status = result(&k, &r, OP_PUTFH)) != NFS4_OK) return done(&r, status);

    if((status = result(&k, &r, OP_LOCKT)) == NFS4ERR_DENIED) get_denied(&r, denied);

    return done(&r, status);
}

uint32_t nfs4_release_lock_state(nfs4_client *client, nfs4_lock_state *lock)
{
    compound   k;
    xdr_reader r;

    if(!lock->has_state) return NFS4_OK;

    lock->has_state = false;
    begin(client, &k, false);

    if(client->minor)
    {
        op(&k, OP_FREE_STATEID);
        put_stateid(&k.w, &lock->stateid);
    }
    else
    {
        op(&k, OP_RELEASE_LOCKOWNER);
        put_owner(&k.w, client, &lock->owner);
    }

    uint32_t status = send(&k, &r);

    if(nfs3_is_rpc_error(status)) return status;

    return done(&r, result(&k, &r, client->minor ? OP_FREE_STATEID : OP_RELEASE_LOCKOWNER));
}

/// Names.

uint32_t nfs4_id_of(const nfs4_names *names, const char *name, bool group)
{
    // A number, as servers that map no names send owners.
    if(name[0])
    {
        uint64_t number = 0;
        size_t   i      = 0;

        while(name[i] >= '0' && name[i] <= '9' && number <= 0xFFFFFFFFu)
            number = number * 10 + (uint32_t)(name[i++] - '0');

        if(!name[i] && number <= 0xFFFFFFFFu) return (uint32_t)number;
    }

    const char *at     = base_strchr(name, '@');
    size_t      length = at ? (size_t)(at - name) : base_strlen(name);
    const char *own    = group ? names->group : names->user;

    // "user@domain" is the user's in NFS.INI's domain, or in any where it gives none.
    if(at && names->domain && names->domain[0] && base_strcasecmp(at + 1, names->domain)) return names->nobody;

    if(own && own[0] && base_strlen(own) == length && !base_strncmp(name, own, length))
        return group ? names->gid : names->uid;

    return names->nobody;
}

/// Errors.

int nfs4_error(uint32_t status)
{
    switch(status)
    {
        case NFS4ERR_SHARE_DENIED:
        case NFS4ERR_FILE_OPEN:
            return ERROR_SHARING_VIOLATION;
        case NFS4ERR_DENIED:
        case NFS4ERR_LOCKED:
        case NFS4ERR_DEADLOCK:
        case NFS4ERR_LOCK_RANGE:
            return ERROR_LOCK_VIOLATION;
        case NFS4ERR_LOCK_NOTSUPP:
        case NFS4ERR_ATTRNOTSUPP:
            return ERROR_NOT_SUPPORTED;
        case NFS4ERR_DELAY:
        case NFS4ERR_GRACE:
            return ERROR_NOT_READY;
        case NFS4ERR_OPENMODE:
        case NFS4ERR_SYMLINK:
        case NFS4ERR_WRONG_TYPE:
            return ERROR_ACCESS_DENIED;
        case NFS4ERR_FHEXPIRED:
            return ERROR_FILE_NOT_FOUND;
        case NFS4ERR_MOVED:
            return ERROR_PATH_NOT_FOUND;
        case NFS4ERR_WRONGSEC:
        case NFS4ERR_WRONG_CRED:
            return DOS64_E_NETWORK_ACCESS_DENIED;
        case NFS4ERR_BADNAME:
        case NFS4ERR_BADCHAR:
            return ERROR_INVALID_NAME;
        case NFS4ERR_BADOWNER:
        case NFS4ERR_BAD_RANGE:
            return ERROR_INVALID_PARAMETER;
        case NFS4ERR_EXPIRED:
        case NFS4ERR_STALE_CLIENTID:
        case NFS4ERR_STALE_STATEID:
        case NFS4ERR_OLD_STATEID:
        case NFS4ERR_BAD_STATEID:
        case NFS4ERR_ADMIN_REVOKED:
        case NFS4ERR_BADSESSION:
        case NFS4ERR_DEADSESSION:
        case NFS4ERR_DELEG_REVOKED:
            return ERROR_INVALID_HANDLE;
        case NFS3ERR_NOT_SYNC:  // NFSv4 has no such error: its number is unused.
            return ERROR_GEN_FAILURE;
        default:
            // NFSv3's numbers mean the same, and the rest is a general failure there.
            return nfs3_error(status);
    }
}

const char *nfs4_status_name(uint32_t status)
{
    static const struct
    {
        uint32_t    status;
        const char *name;
    } names[] = {
        {                    NFS4_OK,                     "NFS4_OK"},
        {               NFS3ERR_PERM,                "NFS4ERR_PERM"},
        {              NFS3ERR_NOENT,               "NFS4ERR_NOENT"},
        {                 NFS3ERR_IO,                  "NFS4ERR_IO"},
        {               NFS3ERR_NXIO,                "NFS4ERR_NXIO"},
        {              NFS3ERR_ACCES,              "NFS4ERR_ACCESS"},
        {              NFS3ERR_EXIST,               "NFS4ERR_EXIST"},
        {               NFS3ERR_XDEV,                "NFS4ERR_XDEV"},
        {             NFS3ERR_NOTDIR,              "NFS4ERR_NOTDIR"},
        {              NFS3ERR_ISDIR,               "NFS4ERR_ISDIR"},
        {              NFS3ERR_INVAL,               "NFS4ERR_INVAL"},
        {               NFS3ERR_FBIG,                "NFS4ERR_FBIG"},
        {              NFS3ERR_NOSPC,               "NFS4ERR_NOSPC"},
        {               NFS3ERR_ROFS,                "NFS4ERR_ROFS"},
        {              NFS3ERR_MLINK,               "NFS4ERR_MLINK"},
        {        NFS3ERR_NAMETOOLONG,         "NFS4ERR_NAMETOOLONG"},
        {           NFS3ERR_NOTEMPTY,            "NFS4ERR_NOTEMPTY"},
        {              NFS3ERR_DQUOT,               "NFS4ERR_DQUOT"},
        {              NFS3ERR_STALE,               "NFS4ERR_STALE"},
        {          NFS3ERR_BADHANDLE,           "NFS4ERR_BADHANDLE"},
        {         NFS3ERR_BAD_COOKIE,          "NFS4ERR_BAD_COOKIE"},
        {            NFS3ERR_NOTSUPP,             "NFS4ERR_NOTSUPP"},
        {           NFS3ERR_TOOSMALL,            "NFS4ERR_TOOSMALL"},
        {        NFS3ERR_SERVERFAULT,         "NFS4ERR_SERVERFAULT"},
        {            NFS3ERR_BADTYPE,             "NFS4ERR_BADTYPE"},
        {              NFS4ERR_DELAY,               "NFS4ERR_DELAY"},
        {               NFS4ERR_SAME,                "NFS4ERR_SAME"},
        {             NFS4ERR_DENIED,              "NFS4ERR_DENIED"},
        {            NFS4ERR_EXPIRED,             "NFS4ERR_EXPIRED"},
        {             NFS4ERR_LOCKED,              "NFS4ERR_LOCKED"},
        {              NFS4ERR_GRACE,               "NFS4ERR_GRACE"},
        {          NFS4ERR_FHEXPIRED,           "NFS4ERR_FHEXPIRED"},
        {       NFS4ERR_SHARE_DENIED,        "NFS4ERR_SHARE_DENIED"},
        {           NFS4ERR_WRONGSEC,            "NFS4ERR_WRONGSEC"},
        {         NFS4ERR_CLID_INUSE,          "NFS4ERR_CLID_INUSE"},
        {           NFS4ERR_RESOURCE,            "NFS4ERR_RESOURCE"},
        {              NFS4ERR_MOVED,               "NFS4ERR_MOVED"},
        {       NFS4ERR_NOFILEHANDLE,        "NFS4ERR_NOFILEHANDLE"},
        {NFS4ERR_MINOR_VERS_MISMATCH, "NFS4ERR_MINOR_VERS_MISMATCH"},
        {     NFS4ERR_STALE_CLIENTID,      "NFS4ERR_STALE_CLIENTID"},
        {      NFS4ERR_STALE_STATEID,       "NFS4ERR_STALE_STATEID"},
        {        NFS4ERR_OLD_STATEID,         "NFS4ERR_OLD_STATEID"},
        {        NFS4ERR_BAD_STATEID,         "NFS4ERR_BAD_STATEID"},
        {          NFS4ERR_BAD_SEQID,           "NFS4ERR_BAD_SEQID"},
        {         NFS4ERR_LOCK_RANGE,          "NFS4ERR_LOCK_RANGE"},
        {            NFS4ERR_SYMLINK,             "NFS4ERR_SYMLINK"},
        {        NFS4ERR_ATTRNOTSUPP,         "NFS4ERR_ATTRNOTSUPP"},
        {           NFS4ERR_NO_GRACE,            "NFS4ERR_NO_GRACE"},
        {             NFS4ERR_BADXDR,              "NFS4ERR_BADXDR"},
        {         NFS4ERR_LOCKS_HELD,          "NFS4ERR_LOCKS_HELD"},
        {           NFS4ERR_OPENMODE,            "NFS4ERR_OPENMODE"},
        {           NFS4ERR_BADOWNER,            "NFS4ERR_BADOWNER"},
        {            NFS4ERR_BADCHAR,             "NFS4ERR_BADCHAR"},
        {            NFS4ERR_BADNAME,             "NFS4ERR_BADNAME"},
        {          NFS4ERR_BAD_RANGE,           "NFS4ERR_BAD_RANGE"},
        {       NFS4ERR_LOCK_NOTSUPP,        "NFS4ERR_LOCK_NOTSUPP"},
        {         NFS4ERR_OP_ILLEGAL,          "NFS4ERR_OP_ILLEGAL"},
        {           NFS4ERR_DEADLOCK,            "NFS4ERR_DEADLOCK"},
        {          NFS4ERR_FILE_OPEN,           "NFS4ERR_FILE_OPEN"},
        {      NFS4ERR_ADMIN_REVOKED,       "NFS4ERR_ADMIN_REVOKED"},
        {         NFS4ERR_BADSESSION,          "NFS4ERR_BADSESSION"},
        {            NFS4ERR_BADSLOT,             "NFS4ERR_BADSLOT"},
        {   NFS4ERR_COMPLETE_ALREADY,    "NFS4ERR_COMPLETE_ALREADY"},
        {     NFS4ERR_SEQ_MISORDERED,      "NFS4ERR_SEQ_MISORDERED"},
        {        NFS4ERR_REQ_TOO_BIG,         "NFS4ERR_REQ_TOO_BIG"},
        {        NFS4ERR_REP_TOO_BIG,         "NFS4ERR_REP_TOO_BIG"},
        { NFS4ERR_RETRY_UNCACHED_REP,  "NFS4ERR_RETRY_UNCACHED_REP"},
        {       NFS4ERR_TOO_MANY_OPS,        "NFS4ERR_TOO_MANY_OPS"},
        {    NFS4ERR_SEQ_FALSE_RETRY,     "NFS4ERR_SEQ_FALSE_RETRY"},
        {        NFS4ERR_DEADSESSION,         "NFS4ERR_DEADSESSION"},
        {         NFS4ERR_WRONG_CRED,          "NFS4ERR_WRONG_CRED"},
        {         NFS4ERR_WRONG_TYPE,          "NFS4ERR_WRONG_TYPE"},
        {      NFS4ERR_DELEG_REVOKED,       "NFS4ERR_DELEG_REVOKED"}
    };

    if(nfs3_is_rpc_error(status)) return oncrpc_status_name((oncrpc_status)(status - NFS3_E_RPC));

    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if(names[i].status == status) return names[i].name;

    return "unknown";
}