// SPDX-License-Identifier: Zlib
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the terms of minizip-ng's own license, zlib's, as the library it is a part of: see its LICENSE.
 */
/**
 * @file mz_strm_os_dos64.c
 * @brief minizip-ng's stream over a file, on DOS64's handles.
 */

#include "mz.h"
#include "mz_strm.h"
#include "mz_strm_os.h"

#include <stdlib.h>

#include <dos64.h>

typedef struct
{
    mz_stream stream;  ///< First, as every stream's.
    int64_t   handle;  ///< -1 when closed.
    int32_t   error;   ///< The last DOS64_E_*.
} mz_stream_dos64;

static mz_stream_vtbl mz_stream_os_vtbl = {mz_stream_os_open,
                                           mz_stream_os_is_open,
                                           mz_stream_os_read,
                                           mz_stream_os_write,
                                           mz_stream_os_tell,
                                           mz_stream_os_seek,
                                           mz_stream_os_close,
                                           mz_stream_os_error,
                                           mz_stream_os_create,
                                           mz_stream_os_delete,
                                           NULL,
                                           NULL};

/** Keeps the error of @p result, a DOS64 call's, and returns @p code for one, else MZ_OK. */
static int32_t keep(mz_stream_dos64 *file, int64_t result, int32_t code)
{
    if(result >= 0) return MZ_OK;

    file->error = (int32_t)-result;
    return code;
}

int32_t mz_stream_os_open(void *stream, const char *path, int32_t mode)
{
    mz_stream_dos64 *file = stream;
    unsigned         flags;

    if(!path) return MZ_PARAM_ERROR;

    // MZ_OPEN_MODE_NOFOLLOW is of symbolic links, which DOS64 has not.
    if((mode & MZ_OPEN_MODE_READWRITE) == MZ_OPEN_MODE_READ)
        flags = DOS64_OPEN_READ;
    else if(mode & MZ_OPEN_MODE_APPEND)
        flags = DOS64_OPEN_READ_WRITE;
    else if(mode & MZ_OPEN_MODE_CREATE)
        flags = DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE;
    else
        return MZ_OPEN_ERROR;

    int64_t handle = dos64_open(path, flags, 0);

    if(handle < 0) return keep(file, handle, MZ_OPEN_ERROR);

    file->handle = handle;

    return mode & MZ_OPEN_MODE_APPEND ? mz_stream_os_seek(stream, 0, MZ_SEEK_END) : MZ_OK;
}

int32_t mz_stream_os_is_open(void *stream)
{
    return ((mz_stream_dos64 *)stream)->handle < 0 ? MZ_OPEN_ERROR : MZ_OK;
}

int32_t mz_stream_os_read(void *stream, void *buf, int32_t size)
{
    mz_stream_dos64 *file = stream;

    if(file->handle < 0) return MZ_OPEN_ERROR;

    int64_t done = dos64_read(file->handle, buf, (size_t)size);

    return done < 0 ? keep(file, done, MZ_READ_ERROR) : (int32_t)done;
}

int32_t mz_stream_os_write(void *stream, const void *buf, int32_t size)
{
    mz_stream_dos64 *file = stream;

    if(file->handle < 0) return MZ_OPEN_ERROR;

    int64_t done = dos64_write(file->handle, buf, (size_t)size);

    // On a full disk DOS writes what fits, which the callers find is not all.
    return done < 0 ? keep(file, done, MZ_WRITE_ERROR) : (int32_t)done;
}

int64_t mz_stream_os_tell(void *stream)
{
    mz_stream_dos64 *file = stream;

    if(file->handle < 0) return MZ_OPEN_ERROR;

    int64_t position = dos64_seek(file->handle, 0, DOS64_SEEK_CURRENT);

    return position < 0 ? keep(file, position, MZ_TELL_ERROR) : position;
}

int32_t mz_stream_os_seek(void *stream, int64_t offset, int32_t origin)
{
    mz_stream_dos64 *file = stream;
    int              from;

    if(file->handle < 0) return MZ_OPEN_ERROR;

    switch(origin)
    {
        case MZ_SEEK_SET: from = DOS64_SEEK_SET; break;
        case MZ_SEEK_CUR: from = DOS64_SEEK_CURRENT; break;
        case MZ_SEEK_END: from = DOS64_SEEK_END; break;
        default: return MZ_SEEK_ERROR;
    }

    return keep(file, dos64_seek(file->handle, offset, from), MZ_SEEK_ERROR);
}

int32_t mz_stream_os_close(void *stream)
{
    mz_stream_dos64 *file = stream;

    if(file->handle < 0) return MZ_OK;

    int64_t result = dos64_close(file->handle);

    file->handle = -1;
    return keep(file, result, MZ_CLOSE_ERROR);
}

int32_t mz_stream_os_error(void *stream) { return ((mz_stream_dos64 *)stream)->error; }

void *mz_stream_os_create(void)
{
    mz_stream_dos64 *file = calloc(1, sizeof(mz_stream_dos64));

    if(!file) return NULL;

    file->stream.vtbl = &mz_stream_os_vtbl;
    file->handle      = -1;
    return file;
}

void mz_stream_os_delete(void **stream)
{
    if(!stream) return;

    free(*stream);
    *stream = NULL;
}

void *mz_stream_os_get_interface(void) { return &mz_stream_os_vtbl; }