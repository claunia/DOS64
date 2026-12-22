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
 * @file dir.c
 * @brief Files and directories by name: KILL, NAME, MKDIR, RMDIR, CHDIR, FILES and SHELL.
 *
 * FILES lists as QBasic 1.1 does, which was read from its screen: the drive's current directory, then each entry in
 * 18 columns (the name in 8, a period and the extension in 4, then "<DIR>" for a directory), as many to a line as fit,
 * then the free space.
 */

#include "io/internal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PATH_MAX_LEN 1024
#define ENTRY_WIDTH  18

/** The length of a path's directory part, with its last separator. */
static size_t dir_part(const char *path)
{
    size_t end = 0;
    for(size_t i = 0; path[i]; i++)
        if(path[i] == '\\' || path[i] == '/' || path[i] == ':') end = i + 1;
    return end;
}

/** Whether a file is open, by its path. */
static bool is_open(rbio *io, const char *path)
{
    char full[PATH_MAX_LEN];
    if(io->host->full_path(io->ctx, path, full, sizeof(full))) return false;
    for(int i = 1; i <= RBIO_FILES_MAX; i++)
        if(io->files[i] != NULL && io->files[i]->path != NULL && strcmp(io->files[i]->path, full) == 0) return true;
    return false;
}

int rbio_kill(rbio *io, const rbrt_str *pattern)
{
    char path[PATH_MAX_LEN];
    int  err = rbio_cstr(pattern, path, sizeof(path));
    if(err) return err;
    if(path[0] == 0) return RB_ERR_FILE_NOT_FOUND;
    const rbio_host *h = io->host;
    void            *search;
    rbio_dirent      e;
    err = h->find_first(io->ctx, path, &search, &e);
    if(err) return err == RB_ERR_PATH_NOT_FOUND ? RB_ERR_FILE_NOT_FOUND : err;
    size_t dir    = dir_part(path);
    bool   killed = false;
    while(!err)
    {
        if(!e.directory)
        {
            char file[PATH_MAX_LEN];
            if(dir + strlen(e.name) >= sizeof(file))
                err = RB_ERR_BAD_FILE_NAME;
            else
            {
                memcpy(file, path, dir);
                strcpy(file + dir, e.name);
                err    = is_open(io, file) ? RB_ERR_FILE_ALREADY_OPEN : h->remove(io->ctx, file);
                killed = true;
            }
            if(err) break;
        }
        err = h->find_next(io->ctx, search, &e);
    }
    h->find_close(io->ctx, search);
    if(err == RB_ERR_FILE_NOT_FOUND) err = killed ? RB_OK : RB_ERR_FILE_NOT_FOUND;
    return err;
}

int rbio_name(rbio *io, const rbrt_str *from, const rbrt_str *to)
{
    char a[PATH_MAX_LEN], b[PATH_MAX_LEN];
    int  err = rbio_cstr(from, a, sizeof(a));
    if(!err) err = rbio_cstr(to, b, sizeof(b));
    if(err) return err;
    if(rbio_wild(a) || rbio_wild(b)) return RB_ERR_BAD_FILE_NAME;
    if(a[0] == 0) return RB_ERR_FILE_NOT_FOUND;
    if(b[0] == 0) return RB_ERR_PATH_NOT_FOUND;
    if(is_open(io, a)) return RB_ERR_FILE_ALREADY_OPEN;
    return io->host->rename(io->ctx, a, b);
}

/** MKDIR, RMDIR and CHDIR: an empty path is Path not found. */
static int directory(rbio *io, const rbrt_str *path, int (*op)(void *, const char *))
{
    char p[PATH_MAX_LEN];
    int  err = rbio_cstr(path, p, sizeof(p));
    if(err) return err;
    if(p[0] == 0) return RB_ERR_PATH_NOT_FOUND;
    if(op == NULL) return RB_ERR_ADVANCED_FEATURE;
    return op(io->ctx, p);
}

int rbio_mkdir(rbio *io, const rbrt_str *path) { return directory(io, path, io->host->mkdir); }

int rbio_rmdir(rbio *io, const rbrt_str *path) { return directory(io, path, io->host->rmdir); }

int rbio_chdir(rbio *io, const rbrt_str *path) { return directory(io, path, io->host->chdir); }

static void put(const rbrt_sink *out, const char *text, size_t len)
{ out->write(out->context, (const uint8_t *)text, len); }

/** An entry as FILES shows it: NAME    .EXT, or a name without a period in 12 columns, then <DIR> or blanks. */
static size_t entry_text(const rbio_dirent *e, char *text, size_t size)
{
    const char *dot  = strchr(e->name, '.');
    size_t      name = dot ? (size_t)(dot - e->name) : strlen(e->name);
    size_t      ext  = dot ? strlen(dot + 1) : 0;
    int         len;
    if(name <= 8 && ext <= 3)
    {
        if(dot)
            len = snprintf(text, size, "%-8.*s.%-3s", (int)name, e->name, dot + 1);
        else
            len = snprintf(text, size, "%-12s", e->name);
    }
    else
        /* A long name, as DOS64 keeps them: as it is, then a blank. */
        len = snprintf(text, size, "%s ", e->name);
    len += snprintf(text + len, size - (size_t)len, e->directory ? "<DIR> " : "      ");
    /* Long entries take whole columns. */
    while(len % ENTRY_WIDTH && (size_t)len + 1 < size) text[len++] = ' ';
    text[len] = 0;
    return (size_t)len;
}

int rbio_files(rbio *io, const rbrt_str *pattern, int width, const rbrt_sink *out)
{
    char path[PATH_MAX_LEN];
    int  err = rbio_cstr(pattern, path, sizeof(path) - 4);
    if(err) return err;
    if(path[0] == 0) strcpy(path, "*.*");
    const rbio_host *h = io->host;
    void            *search;
    rbio_dirent      e;
    err = h->find_first(io->ctx, path, &search, &e);
    if(err) return err == RB_ERR_PATH_NOT_FOUND ? RB_ERR_FILE_NOT_FOUND : err;
    char drive = path[0] && path[1] == ':' ? (char)toupper((unsigned char)path[0]) : 0;
    char cwd[PATH_MAX_LEN];
    err = h->getcwd(io->ctx, drive, cwd, sizeof(cwd));
    if(err)
    {
        h->find_close(io->ctx, search);
        return err;
    }
    put(out, cwd, strlen(cwd));
    put(out, "\r\n", 2);
    size_t column = 0;
    while(!err)
    {
        char   text[300];
        size_t len = entry_text(&e, text, sizeof(text));
        if(column > 0 && column + len > (size_t)width)
        {
            put(out, "\r\n", 2);
            column = 0;
        }
        put(out, text, len);
        column += len;
        err = h->find_next(io->ctx, search, &e);
    }
    h->find_close(io->ctx, search);
    if(err != RB_ERR_FILE_NOT_FOUND) return err;
    if(column > 0) put(out, "\r\n", 2);
    uint64_t bytes = 0;
    err            = h->free_space(io->ctx, drive, &bytes);
    if(err) return err;
    char text[48];
    int  len = snprintf(text, sizeof(text), " %llu Bytes free\r\n", (unsigned long long)bytes);
    put(out, text, (size_t)len);
    return RB_OK;
}

int rbio_shell(rbio *io, const rbrt_str *command)
{
    char cmd[PATH_MAX_LEN];
    int  err = rbio_cstr(command, cmd, sizeof(cmd));
    if(err) return err == RB_ERR_BAD_FILE_NAME ? RB_ERR_ILLEGAL_FUNCTION_CALL : err;
    if(io->host->shell == NULL) return RB_ERR_ADVANCED_FEATURE;
    /* The command inherits the environment as ENVIRON left it, as on QBasic. */
    size_t size = 1;
    for(size_t i = 0; i < io->nenv; i++) size += io->env[i].len + 1;
    char *env = malloc(size), *p = env;
    if(env == NULL) return RB_ERR_OUT_OF_MEMORY;
    for(size_t i = 0; i < io->nenv; i++)
    {
        memcpy(p, io->env[i].text, io->env[i].len);
        p += io->env[i].len;
        *p++ = 0;
    }
    *p  = 0;
    err = io->host->shell(io->ctx, cmd, env);
    free(env);
    return err;
}