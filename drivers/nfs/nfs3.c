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
 * @file nfs3.c
 * @brief NFS version 3's procedures (RFC 1813) and its errors as DOS's.
 */

#include "nfs3.h"
#include <base/string.h>
#include <dos64/ifs.h>

#define BAD_REPLY (NFS3_E_RPC + ONCRPC_E_BAD_REPLY)

/// The protocol's structures.

void nfs3_put_fh(xdr_writer *w, const nfs3_fh *fh)
{ xdr_put_opaque(w, fh->data, fh->length <= NFS3_FHSIZE ? fh->length : NFS3_FHSIZE); }

bool nfs3_get_fh(xdr_reader *r, nfs3_fh *fh)
{
    size_t         length;
    const uint8_t *data = xdr_get_opaque(r, NFS3_FHSIZE, &length);

    fh->length = 0;

    if(r->failed) return false;

    base_memcpy(fh->data, data, length);
    fh->length = (uint32_t)length;
    return true;
}

static void get_time(xdr_reader *r, nfs3_time *time)
{
    time->seconds  = xdr_get_u32(r);
    time->nseconds = xdr_get_u32(r);
}

static void put_time(xdr_writer *w, const nfs3_time *time)
{
    xdr_put_u32(w, time->seconds);
    xdr_put_u32(w, time->nseconds);
}

void nfs3_get_fattr(xdr_reader *r, nfs3_fattr *attr)
{
    attr->type    = xdr_get_u32(r);
    attr->mode    = xdr_get_u32(r);
    attr->nlink   = xdr_get_u32(r);
    attr->uid     = xdr_get_u32(r);
    attr->gid     = xdr_get_u32(r);
    attr->size    = xdr_get_u64(r);
    attr->used    = xdr_get_u64(r);
    attr->rdev[0] = xdr_get_u32(r);
    attr->rdev[1] = xdr_get_u32(r);
    attr->fsid    = xdr_get_u64(r);
    attr->fileid  = xdr_get_u64(r);
    get_time(r, &attr->atime);
    get_time(r, &attr->mtime);
    get_time(r, &attr->ctime);
    attr->has_create = false;

    // A type outside ftype3 would read as attributes left out.
    if(attr->type < NF3REG || attr->type > NF3FIFO) r->failed = true;
}

static void put_set_time(xdr_writer *w, uint32_t how, const nfs3_time *time)
{
    xdr_put_u32(w, how);

    if(how == NFS3_SET_TO_CLIENT_TIME) put_time(w, time);
}

void nfs3_put_sattr(xdr_writer *w, const nfs3_sattr *attr)
{
    static const nfs3_sattr none = {0};

    if(!attr) attr = &none;

    xdr_put_bool(w, attr->set_mode);

    if(attr->set_mode) xdr_put_u32(w, attr->mode);

    xdr_put_bool(w, attr->set_uid);

    if(attr->set_uid) xdr_put_u32(w, attr->uid);

    xdr_put_bool(w, attr->set_gid);

    if(attr->set_gid) xdr_put_u32(w, attr->gid);

    xdr_put_bool(w, attr->set_size);

    if(attr->set_size) xdr_put_u64(w, attr->size);

    put_set_time(w, attr->set_atime, &attr->atime);
    put_set_time(w, attr->set_mtime, &attr->mtime);
}

/** post_op_attr: into @p attr, or passed over where it is NULL; type NFS3_NONE when absent. */
static void get_post_attr(xdr_reader *r, nfs3_fattr *attr)
{
    nfs3_fattr scratch;

    if(!attr) attr = &scratch;

    if(xdr_get_bool(r))
        nfs3_get_fattr(r, attr);
    else
        base_memset(attr, 0, sizeof(*attr));
}

/** wcc_data: the attributes before the call, passed over, and those after it into @p attr. */
static void get_wcc(xdr_reader *r, nfs3_fattr *attr)
{
    if(xdr_get_bool(r))
    {
        xdr_get_u64(r);
        xdr_skip(r, 16);
    }

    get_post_attr(r, attr);
}

/** post_op_fh3: into @p fh, of length 0 when absent. */
static void get_post_fh(xdr_reader *r, nfs3_fh *fh)
{
    nfs3_fh scratch;

    if(!fh) fh = &scratch;

    fh->length = 0;

    if(xdr_get_bool(r)) nfs3_get_fh(r, fh);
}

static void put_dirop(xdr_writer *w, const nfs3_fh *dir, const char *name)
{
    nfs3_put_fh(w, dir);
    xdr_put_string(w, name);
}

/// Calls.

static void begin(oncrpc_client *client, xdr_writer *w, uint32_t procedure)
{ oncrpc_begin(client, w, NFS3_PROGRAM, NFS3_VERSION, procedure); }

/** Sends the call and reads the reply's nfsstat3, with @p r after it. */
static uint32_t call(oncrpc_client *client, xdr_writer *w, xdr_reader *r)
{
    oncrpc_status status = oncrpc_call(client, w, r);

    if(status != ONCRPC_OK) return NFS3_E_RPC + status;

    uint32_t result = xdr_get_u32(r);

    return r->failed ? BAD_REPLY : result;
}

/** @p status, unless the results after it were cut short; a failure below NFS as it is. */
static uint32_t done(const xdr_reader *r, uint32_t status)
{ return !nfs3_is_rpc_error(status) && r->failed ? BAD_REPLY : status; }

uint32_t nfs3_null(oncrpc_client *client)
{
    xdr_writer w;
    xdr_reader r;

    begin(client, &w, NFS3PROC_NULL);

    oncrpc_status status = oncrpc_call(client, &w, &r);

    return status == ONCRPC_OK ? NFS3_OK : NFS3_E_RPC + status;
}

uint32_t nfs3_getattr(oncrpc_client *client, const nfs3_fh *fh, nfs3_fattr *attr)
{
    xdr_writer w;
    xdr_reader r;

    base_memset(attr, 0, sizeof(*attr));
    begin(client, &w, NFS3PROC_GETATTR);
    nfs3_put_fh(&w, fh);

    uint32_t status = call(client, &w, &r);

    if(status == NFS3_OK) nfs3_get_fattr(&r, attr);

    return done(&r, status);
}

uint32_t nfs3_setattr(oncrpc_client *client, const nfs3_fh *fh, const nfs3_sattr *set, const nfs3_time *guard,
                      nfs3_fattr *attr)
{
    xdr_writer w;
    xdr_reader r;

    begin(client, &w, NFS3PROC_SETATTR);
    nfs3_put_fh(&w, fh);
    nfs3_put_sattr(&w, set);
    xdr_put_bool(&w, guard != NULL);

    if(guard) put_time(&w, guard);

    uint32_t status = call(client, &w, &r);

    if(nfs3_is_rpc_error(status)) return status;

    get_wcc(&r, attr);
    return done(&r, status);
}

uint32_t nfs3_lookup(oncrpc_client *client, const nfs3_fh *dir, const char *name, nfs3_fh *fh, nfs3_fattr *attr)
{
    xdr_writer w;
    xdr_reader r;

    fh->length = 0;
    begin(client, &w, NFS3PROC_LOOKUP);
    put_dirop(&w, dir, name);

    uint32_t status = call(client, &w, &r);

    if(status == NFS3_OK)
    {
        nfs3_get_fh(&r, fh);
        get_post_attr(&r, attr);
    }
    else if(attr)
        base_memset(attr, 0, sizeof(*attr));

    // The directory's attributes, in both.
    if(!nfs3_is_rpc_error(status)) get_post_attr(&r, NULL);

    return done(&r, status);
}

uint32_t nfs3_access(oncrpc_client *client, const nfs3_fh *fh, uint32_t access, uint32_t *granted, nfs3_fattr *attr)
{
    xdr_writer w;
    xdr_reader r;

    *granted = 0;
    begin(client, &w, NFS3PROC_ACCESS);
    nfs3_put_fh(&w, fh);
    xdr_put_u32(&w, access);

    uint32_t status = call(client, &w, &r);

    if(nfs3_is_rpc_error(status)) return status;

    get_post_attr(&r, attr);

    if(status == NFS3_OK) *granted = xdr_get_u32(&r);

    return done(&r, status);
}

uint32_t nfs3_readlink(oncrpc_client *client, const nfs3_fh *fh, char *target, size_t size)
{
    xdr_writer w;
    xdr_reader r;

    if(size) target[0] = '\0';

    begin(client, &w, NFS3PROC_READLINK);
    nfs3_put_fh(&w, fh);

    uint32_t status = call(client, &w, &r);

    if(nfs3_is_rpc_error(status)) return status;

    get_post_attr(&r, NULL);

    if(status == NFS3_OK) xdr_get_string(&r, target, size);

    return done(&r, status);
}

uint32_t nfs3_read(oncrpc_client *client, const nfs3_fh *fh, uint64_t offset, uint32_t count, void *data, uint32_t *got,
                   bool *eof, nfs3_fattr *attr)
{
    xdr_writer w;
    xdr_reader r;

    *got = 0;
    *eof = false;
    begin(client, &w, NFS3PROC_READ);
    nfs3_put_fh(&w, fh);
    xdr_put_u64(&w, offset);
    xdr_put_u32(&w, count);

    uint32_t status = call(client, &w, &r);

    if(nfs3_is_rpc_error(status)) return status;

    get_post_attr(&r, attr);

    if(status != NFS3_OK) return done(&r, status);

    uint32_t       length = xdr_get_u32(&r);
    bool           end    = xdr_get_bool(&r);
    size_t         bytes;
    const uint8_t *from = xdr_get_opaque(&r, count, &bytes);

    // The count and the data's length must agree, and be no more than was asked.
    if(r.failed || bytes != length) return BAD_REPLY;

    base_memcpy(data, from, bytes);
    *got = length;
    *eof = end;
    return NFS3_OK;
}

uint32_t nfs3_write(oncrpc_client *client, const nfs3_fh *fh, uint64_t offset, const void *data, uint32_t count,
                    uint32_t stable, uint32_t *written, uint32_t *committed, uint8_t verifier[NFS3_WRITEVERF],
                    nfs3_fattr *attr)
{
    xdr_writer w;
    xdr_reader r;

    *written = *committed = 0;
    base_memset(verifier, 0, NFS3_WRITEVERF);
    begin(client, &w, NFS3PROC_WRITE);
    nfs3_put_fh(&w, fh);
    xdr_put_u64(&w, offset);
    xdr_put_u32(&w, count);
    xdr_put_u32(&w, stable);
    xdr_put_opaque(&w, data, count);

    uint32_t status = call(client, &w, &r);

    if(nfs3_is_rpc_error(status)) return status;

    get_wcc(&r, attr);

    if(status == NFS3_OK)
    {
        uint32_t taken = xdr_get_u32(&r);
        uint32_t how   = xdr_get_u32(&r);

        xdr_get_fixed(&r, verifier, NFS3_WRITEVERF);

        if(r.failed || taken > count || how > NFS3_FILE_SYNC) return BAD_REPLY;

        *written   = taken;
        *committed = how;
    }

    return done(&r, status);
}

/** The results of CREATE, MKDIR and SYMLINK: the new object's handle and attributes, and the directory's wcc_data. */
static uint32_t created(oncrpc_client *client, xdr_writer *w, nfs3_fh *fh, nfs3_fattr *attr)
{
    xdr_reader r;

    if(fh) fh->length = 0;

    if(attr) base_memset(attr, 0, sizeof(*attr));

    uint32_t status = call(client, w, &r);

    if(nfs3_is_rpc_error(status)) return status;

    if(status == NFS3_OK)
    {
        get_post_fh(&r, fh);
        get_post_attr(&r, attr);
    }

    get_wcc(&r, NULL);
    return done(&r, status);
}

uint32_t nfs3_create(oncrpc_client *client, const nfs3_fh *dir, const char *name, uint32_t mode, const nfs3_sattr *set,
                     const uint8_t verifier[NFS3_CREATEVERF], nfs3_fh *fh, nfs3_fattr *attr)
{
    xdr_writer w;

    begin(client, &w, NFS3PROC_CREATE);
    put_dirop(&w, dir, name);
    xdr_put_u32(&w, mode);

    if(mode == NFS3_EXCLUSIVE)
        xdr_put_fixed(&w, verifier, NFS3_CREATEVERF);
    else
        nfs3_put_sattr(&w, set);

    return created(client, &w, fh, attr);
}

uint32_t nfs3_mkdir(oncrpc_client *client, const nfs3_fh *dir, const char *name, const nfs3_sattr *set, nfs3_fh *fh,
                    nfs3_fattr *attr)
{
    xdr_writer w;

    begin(client, &w, NFS3PROC_MKDIR);
    put_dirop(&w, dir, name);
    nfs3_put_sattr(&w, set);
    return created(client, &w, fh, attr);
}

uint32_t nfs3_symlink(oncrpc_client *client, const nfs3_fh *dir, const char *name, const char *target,
                      const nfs3_sattr *set, nfs3_fh *fh, nfs3_fattr *attr)
{
    xdr_writer w;

    begin(client, &w, NFS3PROC_SYMLINK);
    put_dirop(&w, dir, name);
    nfs3_put_sattr(&w, set);
    xdr_put_string(&w, target);
    return created(client, &w, fh, attr);
}

/** REMOVE and RMDIR: the name, and the directory's wcc_data back. */
static uint32_t remove_name(oncrpc_client *client, uint32_t procedure, const nfs3_fh *dir, const char *name)
{
    xdr_writer w;
    xdr_reader r;

    begin(client, &w, procedure);
    put_dirop(&w, dir, name);

    uint32_t status = call(client, &w, &r);

    if(nfs3_is_rpc_error(status)) return status;

    get_wcc(&r, NULL);
    return done(&r, status);
}

uint32_t nfs3_remove(oncrpc_client *client, const nfs3_fh *dir, const char *name)
{ return remove_name(client, NFS3PROC_REMOVE, dir, name); }

uint32_t nfs3_rmdir(oncrpc_client *client, const nfs3_fh *dir, const char *name)
{ return remove_name(client, NFS3PROC_RMDIR, dir, name); }

uint32_t nfs3_rename(oncrpc_client *client, const nfs3_fh *from, const char *from_name, const nfs3_fh *to,
                     const char *to_name)
{
    xdr_writer w;
    xdr_reader r;

    begin(client, &w, NFS3PROC_RENAME);
    put_dirop(&w, from, from_name);
    put_dirop(&w, to, to_name);

    uint32_t status = call(client, &w, &r);

    if(nfs3_is_rpc_error(status)) return status;

    get_wcc(&r, NULL);
    get_wcc(&r, NULL);
    return done(&r, status);
}

/** READDIR's and READDIRPLUS's results: the directory's attributes, the verifier, the entries and eof. */
static uint32_t listed(oncrpc_client *client, xdr_writer *w, bool plus, nfs3_readdir_state *state, nfs3_entry_fn fn,
                       void *context)
{
    xdr_reader r;
    uint32_t   status = call(client, w, &r);

    if(nfs3_is_rpc_error(status)) return status;

    get_post_attr(&r, &state->dir_attr);

    if(status != NFS3_OK) return done(&r, status);

    uint8_t verifier[NFS3_COOKIEVERF];

    xdr_get_fixed(&r, verifier, sizeof(verifier));

    nfs3_entry entry;
    uint64_t   cookie  = state->cookie;
    bool       stopped = false;
    uint32_t   entries = 0;

    while(!stopped && xdr_get_bool(&r))
    {
        entries++;

        size_t         length;
        const uint8_t *name;

        entry.fileid = xdr_get_u64(&r);
        name         = xdr_get_opaque(&r, r.size, &length);
        entry.cookie = xdr_get_u64(&r);
        base_memset(&entry.attr, 0, sizeof(entry.attr));
        entry.fh.length = 0;

        if(plus)
        {
            get_post_attr(&r, &entry.attr);
            get_post_fh(&r, &entry.fh);
        }

        if(r.failed) return BAD_REPLY;

        cookie = entry.cookie;

        // A name no DOS program could open, too long or holding a NUL, is passed over.
        if(length > NFS3_NAME_MAX || base_memchr(name, '\0', length)) continue;

        base_memcpy(entry.name, name, length);
        entry.name[length] = '\0';
        stopped            = !fn(context, &entry);
    }

    bool eof = stopped ? false : xdr_get_bool(&r);

    if(r.failed) return BAD_REPLY;

    // No entry and not the last reply, as nfs-ganesha answers a count too small for one: asked again, it would
    // answer the same for ever.
    if(!entries && !eof) return NFS3ERR_TOOSMALL;

    state->cookie = cookie;
    state->eof    = eof;
    base_memcpy(state->verifier, verifier, sizeof(verifier));
    return NFS3_OK;
}

uint32_t nfs3_readdir(oncrpc_client *client, const nfs3_fh *dir, nfs3_readdir_state *state, uint32_t count,
                      nfs3_entry_fn fn, void *context)
{
    xdr_writer w;

    begin(client, &w, NFS3PROC_READDIR);
    nfs3_put_fh(&w, dir);
    xdr_put_u64(&w, state->cookie);
    xdr_put_fixed(&w, state->verifier, NFS3_COOKIEVERF);
    xdr_put_u32(&w, count);
    return listed(client, &w, false, state, fn, context);
}

uint32_t nfs3_readdirplus(oncrpc_client *client, const nfs3_fh *dir, nfs3_readdir_state *state, uint32_t dircount,
                          uint32_t maxcount, nfs3_entry_fn fn, void *context)
{
    xdr_writer w;

    begin(client, &w, NFS3PROC_READDIRPLUS);
    nfs3_put_fh(&w, dir);
    xdr_put_u64(&w, state->cookie);
    xdr_put_fixed(&w, state->verifier, NFS3_COOKIEVERF);
    xdr_put_u32(&w, dircount);
    xdr_put_u32(&w, maxcount);
    return listed(client, &w, true, state, fn, context);
}

/** FSSTAT, FSINFO and PATHCONF: the handle, and the object's attributes before the results. */
static uint32_t fs_query(oncrpc_client *client, uint32_t procedure, const nfs3_fh *fh, xdr_reader *r)
{
    xdr_writer w;

    begin(client, &w, procedure);
    nfs3_put_fh(&w, fh);

    uint32_t status = call(client, &w, r);

    if(nfs3_is_rpc_error(status)) return status;

    get_post_attr(r, NULL);
    return done(r, status);
}

uint32_t nfs3_fsstat(oncrpc_client *client, const nfs3_fh *fh, nfs3_fsstat_result *stat)
{
    xdr_reader r;

    base_memset(stat, 0, sizeof(*stat));

    uint32_t status = fs_query(client, NFS3PROC_FSSTAT, fh, &r);

    if(status != NFS3_OK) return status;

    stat->tbytes   = xdr_get_u64(&r);
    stat->fbytes   = xdr_get_u64(&r);
    stat->abytes   = xdr_get_u64(&r);
    stat->tfiles   = xdr_get_u64(&r);
    stat->ffiles   = xdr_get_u64(&r);
    stat->afiles   = xdr_get_u64(&r);
    stat->invarsec = xdr_get_u32(&r);
    return done(&r, status);
}

uint32_t nfs3_fsinfo(oncrpc_client *client, const nfs3_fh *fh, nfs3_fsinfo_result *info)
{
    xdr_reader r;

    base_memset(info, 0, sizeof(*info));

    uint32_t status = fs_query(client, NFS3PROC_FSINFO, fh, &r);

    if(status != NFS3_OK) return status;

    info->rtmax       = xdr_get_u32(&r);
    info->rtpref      = xdr_get_u32(&r);
    info->rtmult      = xdr_get_u32(&r);
    info->wtmax       = xdr_get_u32(&r);
    info->wtpref      = xdr_get_u32(&r);
    info->wtmult      = xdr_get_u32(&r);
    info->dtpref      = xdr_get_u32(&r);
    info->maxfilesize = xdr_get_u64(&r);
    get_time(&r, &info->time_delta);
    info->properties = xdr_get_u32(&r);
    return done(&r, status);
}

uint32_t nfs3_pathconf(oncrpc_client *client, const nfs3_fh *fh, nfs3_pathconf_result *conf)
{
    xdr_reader r;

    base_memset(conf, 0, sizeof(*conf));

    uint32_t status = fs_query(client, NFS3PROC_PATHCONF, fh, &r);

    if(status != NFS3_OK) return status;

    conf->linkmax          = xdr_get_u32(&r);
    conf->name_max         = xdr_get_u32(&r);
    conf->no_trunc         = xdr_get_bool(&r);
    conf->chown_restricted = xdr_get_bool(&r);
    conf->case_insensitive = xdr_get_bool(&r);
    conf->case_preserving  = xdr_get_bool(&r);
    return done(&r, status);
}

uint32_t nfs3_commit(oncrpc_client *client, const nfs3_fh *fh, uint64_t offset, uint32_t count,
                     uint8_t verifier[NFS3_WRITEVERF])
{
    xdr_writer w;
    xdr_reader r;

    base_memset(verifier, 0, NFS3_WRITEVERF);
    begin(client, &w, NFS3PROC_COMMIT);
    nfs3_put_fh(&w, fh);
    xdr_put_u64(&w, offset);
    xdr_put_u32(&w, count);

    uint32_t status = call(client, &w, &r);

    if(nfs3_is_rpc_error(status)) return status;

    get_wcc(&r, NULL);

    if(status == NFS3_OK) xdr_get_fixed(&r, verifier, NFS3_WRITEVERF);

    return done(&r, status);
}

/// Errors.

int nfs3_error(uint32_t status)
{
    if(nfs3_is_rpc_error(status))
    {
        switch((oncrpc_status)(status - NFS3_E_RPC))
        {
            case ONCRPC_OK:
                return 0;
            case ONCRPC_E_TRANSPORT:
                return ERROR_NOT_READY;  // The server went away: as a drive with no disk.
            case ONCRPC_E_AUTH_ERROR:
                return DOS64_E_NETWORK_ACCESS_DENIED;
            case ONCRPC_E_PROG_UNAVAIL:
            case ONCRPC_E_PROG_MISMATCH:
            case ONCRPC_E_PROC_UNAVAIL:
                return ERROR_NOT_SUPPORTED;
            default:
                return ERROR_GEN_FAILURE;
        }
    }

    switch(status)
    {
        case NFS3_OK:
            return 0;
        case NFS3ERR_PERM:
        case NFS3ERR_ACCES:
        case NFS3ERR_ISDIR:
        case NFS3ERR_BADTYPE:
            return ERROR_ACCESS_DENIED;
        case NFS3ERR_NOENT:
        case NFS3ERR_STALE:
        case NFS3ERR_BADHANDLE:
            return ERROR_FILE_NOT_FOUND;
        case NFS3ERR_NOTDIR:
        case NFS3ERR_REMOTE:
            return ERROR_PATH_NOT_FOUND;
        case NFS3ERR_EXIST:
            return ERROR_FILE_EXISTS;
        case NFS3ERR_XDEV:
            return ERROR_NOT_SAME_DEVICE;
        case NFS3ERR_INVAL:
        case NFS3ERR_NOT_SYNC:
            return ERROR_INVALID_PARAMETER;
        case NFS3ERR_FBIG:
        case NFS3ERR_NOSPC:
        case NFS3ERR_DQUOT:
            return ERROR_DISK_FULL;
        case NFS3ERR_ROFS:
            return ERROR_WRITE_PROTECT;
        case NFS3ERR_MLINK:
            return ERROR_CANNOT_MAKE;
        case NFS3ERR_NAMETOOLONG:
            return ERROR_INVALID_NAME;
        case NFS3ERR_NOTEMPTY:
            return ERROR_DIR_NOT_EMPTY;
        case NFS3ERR_NODEV:
        case NFS3ERR_NOTSUPP:
            return ERROR_NOT_SUPPORTED;
        case NFS3ERR_TOOSMALL:
            return ERROR_BUFFER_OVERFLOW;
        case NFS3ERR_NXIO:
        case NFS3ERR_JUKEBOX:
            return ERROR_NOT_READY;
        default:  // NFS3ERR_IO, NFS3ERR_SERVERFAULT, NFS3ERR_BAD_COOKIE and what RFC 1813 has not.
            return ERROR_GEN_FAILURE;
    }
}

const char *nfs3_status_name(uint32_t status)
{
    static const struct
    {
        uint32_t    status;
        const char *name;
    } names[] = {
        {            NFS3_OK,             "NFS3_OK"},
        {       NFS3ERR_PERM,        "NFS3ERR_PERM"},
        {      NFS3ERR_NOENT,       "NFS3ERR_NOENT"},
        {         NFS3ERR_IO,          "NFS3ERR_IO"},
        {       NFS3ERR_NXIO,        "NFS3ERR_NXIO"},
        {      NFS3ERR_ACCES,       "NFS3ERR_ACCES"},
        {      NFS3ERR_EXIST,       "NFS3ERR_EXIST"},
        {       NFS3ERR_XDEV,        "NFS3ERR_XDEV"},
        {      NFS3ERR_NODEV,       "NFS3ERR_NODEV"},
        {     NFS3ERR_NOTDIR,      "NFS3ERR_NOTDIR"},
        {      NFS3ERR_ISDIR,       "NFS3ERR_ISDIR"},
        {      NFS3ERR_INVAL,       "NFS3ERR_INVAL"},
        {       NFS3ERR_FBIG,        "NFS3ERR_FBIG"},
        {      NFS3ERR_NOSPC,       "NFS3ERR_NOSPC"},
        {       NFS3ERR_ROFS,        "NFS3ERR_ROFS"},
        {      NFS3ERR_MLINK,       "NFS3ERR_MLINK"},
        {NFS3ERR_NAMETOOLONG, "NFS3ERR_NAMETOOLONG"},
        {   NFS3ERR_NOTEMPTY,    "NFS3ERR_NOTEMPTY"},
        {      NFS3ERR_DQUOT,       "NFS3ERR_DQUOT"},
        {      NFS3ERR_STALE,       "NFS3ERR_STALE"},
        {     NFS3ERR_REMOTE,      "NFS3ERR_REMOTE"},
        {  NFS3ERR_BADHANDLE,   "NFS3ERR_BADHANDLE"},
        {   NFS3ERR_NOT_SYNC,    "NFS3ERR_NOT_SYNC"},
        { NFS3ERR_BAD_COOKIE,  "NFS3ERR_BAD_COOKIE"},
        {    NFS3ERR_NOTSUPP,     "NFS3ERR_NOTSUPP"},
        {   NFS3ERR_TOOSMALL,    "NFS3ERR_TOOSMALL"},
        {NFS3ERR_SERVERFAULT, "NFS3ERR_SERVERFAULT"},
        {    NFS3ERR_BADTYPE,     "NFS3ERR_BADTYPE"},
        {    NFS3ERR_JUKEBOX,     "NFS3ERR_JUKEBOX"}
    };

    if(nfs3_is_rpc_error(status)) return oncrpc_status_name((oncrpc_status)(status - NFS3_E_RPC));

    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if(names[i].status == status) return names[i].name;

    return "unknown";
}