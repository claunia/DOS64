// SPDX-License-Identifier: MIT
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the MIT license, as libuv is; see third_party/cmake/Utilities/cmlibuv/LICENSE.
 */
/**
 * @file fs.c
 * @brief libuv's file system requests on DOS64.
 *
 * Requests are done at once, on DOS64's API (D120): without a callback the result is returned, with one it is called
 * back from the loop. Links are not DOS's: link and symlink give UV_ENOTSUP.
 */

#include <string.h>
#include <time.h>

#include "internal.h"

/** POSIX's file kinds and permissions in uv_stat_t's st_mode, which libuv's users read. */
#define MODE_DIRECTORY 0040000
#define MODE_REGULAR   0100000

static void init(uv_loop_t *loop, uv_fs_t *req, uv_fs_type type, const char *path, uv_fs_cb cb)
{
    UV_REQ_INIT(req, UV_FS);
    req->fs_type = type;
    req->loop    = loop;
    req->cb      = cb;
    req->result  = 0;
    req->ptr     = NULL;
    req->path    = NULL;
    memset(&req->statbuf, 0, sizeof(req->statbuf));

    if(path) req->path = uv__strdup(path);
}

/** Ends @p req with @p result: returned without a callback, called back from the loop with one. */
static int done(uv_fs_t *req, int64_t result)
{
    req->result = result;

    if(req->cb == NULL) return (int)(result < 0 ? result : (result > 0x7FFFFFFF ? 0 : result));

    uv__req_register(req->loop);
    uv__dos64_complete(req->loop, (uv_req_t *)req);

    return 0;
}

static int64_t error_of(int64_t result) { return result < 0 ? uv__dos64_error(result) : result; }

void uv_fs_req_cleanup(uv_fs_t *req)
{
    if(req == NULL) return;

    uv__free((char *)req->path);
    req->path = NULL;

    if(req->fs_type == UV_FS_REALPATH || req->fs_type == UV_FS_READLINK) uv__free(req->ptr);

    req->ptr = NULL;
}

int uv_fs_get_system_error(const uv_fs_t *req) { return (int)-req->result; }

static void time_of(const dos64_time *time, uv_timespec_t *out)
{
    struct tm tm = {0};

    if(time->year == 0) return;

    tm.tm_year   = time->year - 1900;
    tm.tm_mon    = time->month - 1;
    tm.tm_mday   = time->day;
    tm.tm_hour   = time->hour;
    tm.tm_min    = time->minute;
    tm.tm_sec    = time->second;
    tm.tm_isdst  = -1;
    out->tv_sec  = (long)mktime(&tm);
    out->tv_nsec = (long)time->hundredths * 10000000L;
}

static void stat_of(const dos64_file_info *info, uv_stat_t *stat)
{
    memset(stat, 0, sizeof(*stat));
    stat->st_dev   = info->drive;
    stat->st_nlink = 1;
    stat->st_size  = info->size;

    if(info->attributes & DOS64_ATTR_DIRECTORY)
        stat->st_mode = MODE_DIRECTORY | 0755;
    else
        stat->st_mode = MODE_REGULAR | ((info->attributes & DOS64_ATTR_READ_ONLY) ? 0444 : 0644);

    time_of(&info->accessed, &stat->st_atim);
    time_of(&info->modified, &stat->st_mtim);
    time_of(&info->modified, &stat->st_ctim);
    time_of(&info->created, &stat->st_birthtim);
}

int uv_fs_open(uv_loop_t *loop, uv_fs_t *req, const char *path, int flags, int mode, uv_fs_cb cb)
{
    (void)mode;

    init(loop, req, UV_FS_OPEN, path, cb);

    // uv_fs_open()'s flags are DOS64's (uv/dos64.h).
    return done(req, error_of(dos64_open(path, (unsigned)flags, 0)));
}

int uv_fs_close(uv_loop_t *loop, uv_fs_t *req, uv_file file, uv_fs_cb cb)
{
    init(loop, req, UV_FS_CLOSE, NULL, cb);
    uv__dos64_close(file);

    return done(req, 0);
}

int uv_fs_read(uv_loop_t *loop, uv_fs_t *req, uv_file file, const uv_buf_t bufs[], unsigned int nbufs, int64_t offset,
               uv_fs_cb cb)
{
    int64_t total = 0;

    init(loop, req, UV_FS_READ, NULL, cb);

    if(offset >= 0)
    {
        int64_t moved = dos64_seek(file, offset, DOS64_SEEK_SET);

        if(moved < 0) return done(req, error_of(moved));
    }

    for(unsigned int i = 0; i < nbufs; i++)
    {
        int64_t read = dos64_read(file, bufs[i].base, bufs[i].len);

        if(read < 0) return done(req, total ? total : error_of(read));

        total += read;

        if((size_t)read < bufs[i].len) break;
    }

    return done(req, total);
}

int uv_fs_write(uv_loop_t *loop, uv_fs_t *req, uv_file file, const uv_buf_t bufs[], unsigned int nbufs, int64_t offset,
                uv_fs_cb cb)
{
    int64_t total = 0;

    init(loop, req, UV_FS_WRITE, NULL, cb);

    if(offset >= 0)
    {
        int64_t moved = dos64_seek(file, offset, DOS64_SEEK_SET);

        if(moved < 0) return done(req, error_of(moved));
    }

    for(unsigned int i = 0; i < nbufs; i++)
    {
        int64_t written = dos64_write(file, bufs[i].base, bufs[i].len);

        if(written < 0) return done(req, total ? total : error_of(written));

        total += written;
    }

    return done(req, total);
}

int uv_fs_stat(uv_loop_t *loop, uv_fs_t *req, const char *path, uv_fs_cb cb)
{
    dos64_file_info info;
    int64_t         result;

    init(loop, req, UV_FS_STAT, path, cb);
    result = dos64_get_info(path, &info);

    if(result >= 0)
    {
        stat_of(&info, &req->statbuf);
        req->ptr = &req->statbuf;
    }

    return done(req, result < 0 ? error_of(result) : 0);
}

int uv_fs_lstat(uv_loop_t *loop, uv_fs_t *req, const char *path, uv_fs_cb cb)
{
    int result = uv_fs_stat(loop, req, path, cb);

    req->fs_type = UV_FS_LSTAT;

    return result;
}

int uv_fs_fstat(uv_loop_t *loop, uv_fs_t *req, uv_file file, uv_fs_cb cb)
{
    dos64_file_info info;
    int64_t         result;

    init(loop, req, UV_FS_FSTAT, NULL, cb);
    result = dos64_handle_info(file, &info);

    if(result >= 0)
    {
        stat_of(&info, &req->statbuf);
        req->ptr = &req->statbuf;
    }

    return done(req, result < 0 ? error_of(result) : 0);
}

int uv_fs_realpath(uv_loop_t *loop, uv_fs_t *req, const char *path, uv_fs_cb cb)
{
    char    full[1024];
    int64_t result;

    init(loop, req, UV_FS_REALPATH, path, cb);
    result = dos64_truename(path, full, sizeof(full));

    if(result >= 0 && dos64_get_attributes(full) < 0) result = dos64_get_attributes(full);

    if(result >= 0)
    {
        req->ptr = uv__strdup(full);

        if(req->ptr == NULL) return done(req, UV_ENOMEM);
    }

    return done(req, result < 0 ? error_of(result) : 0);
}

int uv_fs_unlink(uv_loop_t *loop, uv_fs_t *req, const char *path, uv_fs_cb cb)
{
    int64_t result;

    init(loop, req, UV_FS_UNLINK, path, cb);

    // DOS64's delete takes wildcards, which name no file here.
    if(strpbrk(path, "*?")) return done(req, UV_ENOENT);

    result = dos64_delete(path);

    return done(req, result < 0 ? error_of(result) : 0);
}

int uv_fs_mkdir(uv_loop_t *loop, uv_fs_t *req, const char *path, int mode, uv_fs_cb cb)
{
    int64_t result;

    (void)mode;

    init(loop, req, UV_FS_MKDIR, path, cb);
    result = dos64_mkdir(path);

    // DOS answers "access denied" for a name that is taken.
    if(result < 0 && dos64_get_attributes(path) >= 0) return done(req, UV_EEXIST);

    return done(req, result < 0 ? error_of(result) : 0);
}

int uv_fs_rmdir(uv_loop_t *loop, uv_fs_t *req, const char *path, uv_fs_cb cb)
{
    int64_t result;

    init(loop, req, UV_FS_RMDIR, path, cb);
    result = dos64_rmdir(path);

    return done(req, result < 0 ? error_of(result) : 0);
}

int uv_fs_rename(uv_loop_t *loop, uv_fs_t *req, const char *path, const char *new_path, uv_fs_cb cb)
{
    int64_t result;

    init(loop, req, UV_FS_RENAME, path, cb);

    // POSIX's rename() replaces its target, which DOS's does not.
    if(dos64_get_attributes(new_path) >= 0 && dos64_stricmp(path, new_path) != 0) dos64_delete(new_path);

    result = dos64_rename(path, new_path);

    return done(req, result < 0 ? error_of(result) : 0);
}

int uv_fs_link(uv_loop_t *loop, uv_fs_t *req, const char *path, const char *new_path, uv_fs_cb cb)
{
    (void)new_path;

    init(loop, req, UV_FS_LINK, path, cb);

    return done(req, UV_ENOTSUP);
}

int uv_fs_symlink(uv_loop_t *loop, uv_fs_t *req, const char *path, const char *new_path, int flags, uv_fs_cb cb)
{
    (void)new_path;
    (void)flags;

    init(loop, req, UV_FS_SYMLINK, path, cb);

    return done(req, UV_ENOTSUP);
}

int uv_fs_readlink(uv_loop_t *loop, uv_fs_t *req, const char *path, uv_fs_cb cb)
{
    init(loop, req, UV_FS_READLINK, path, cb);

    return done(req, UV_EINVAL);
}