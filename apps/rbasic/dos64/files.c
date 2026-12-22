// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file files.c
 * @brief RBASIC's files and devices on DOS64: io/files.h's callbacks with libdos64 (D325, D328).
 *
 * Files are DOS64's handles, read and written at the position the runtime gives. DOS64's errors become QBasic's
 * numbers as DOS's did in QBasic. SCRN: and KYBD: are the console's, CONS: is standard output (the console's screen
 * unless it is redirected), LPTn: and COMn: DOS64's devices of those names, a serial port set up with
 * dos64_port_set() and read only for what it has received, so that a read never waits. SHELL runs COMSPEC, or
 * COMMAND.COM, with /C and the command, and afterwards takes what it left on the text screen into the console.
 */

#include "dos64/host.h"

#include <ctype.h>
#include <dos64.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** A handle as a callback's pointer: never NULL, as handle 0 is a valid one. */
#define TO_PTR(handle) ((void *)(intptr_t)((handle) + 1))
#define TO_HANDLE(ptr) ((int64_t)(intptr_t)(ptr) - 1)

/** QBasic's error for one of DOS64's, as QBasic reported DOS's. */
static int error(int64_t result)
{
    switch((int)-result)
    {
        case DOS64_E_FILE_NOT_FOUND:
            return RB_ERR_FILE_NOT_FOUND;
        case DOS64_E_PATH_NOT_FOUND:
        case DOS64_E_INVALID_DRIVE:
            return RB_ERR_PATH_NOT_FOUND;
        case DOS64_E_TOO_MANY_OPEN:
            return RB_ERR_TOO_MANY_FILES;
        case DOS64_E_NO_MEMORY:
            return RB_ERR_OUT_OF_MEMORY;
        case DOS64_E_WRITE_PROTECT:
        case DOS64_E_SHARING_VIOLATION:
        case DOS64_E_LOCK_VIOLATION:
        case DOS64_E_SHARING_BUFFER_FULL:
            return RB_ERR_PERMISSION_DENIED;
        case DOS64_E_NOT_READY:
            return RB_ERR_DISK_NOT_READY;
        case DOS64_E_SEEK:
        case DOS64_E_READ_FAULT:
        case DOS64_E_WRITE_FAULT:
        case DOS64_E_INVALID_DATA:
            return RB_ERR_DISK_MEDIA;
        case DOS64_E_GENERAL_FAILURE:
            return RB_ERR_DEVICE_IO;
        case DOS64_E_DISK_FULL:
            return RB_ERR_DISK_FULL;
        case DOS64_E_FILE_EXISTS:
            return RB_ERR_FILE_ALREADY_EXISTS;
        case DOS64_E_NOT_SAME_DEVICE:
            return RB_ERR_RENAME_ACROSS_DISKS;
        case DOS64_E_INVALID_NAME:
            return RB_ERR_BAD_FILE_NAME;
        case DOS64_E_NOT_SUPPORTED:
            return RB_ERR_ADVANCED_FEATURE;
        case DOS64_E_TIMED_OUT:
            return RB_ERR_DEVICE_TIMEOUT;
        default:
            return RB_ERR_PATH_FILE_ACCESS;
    }
}

/** Whether a path names a directory. */
static bool is_directory(const char *path)
{
    int64_t attributes = dos64_get_attributes(path);

    return attributes >= 0 && attributes & DOS64_ATTR_DIRECTORY;
}

/* ---- Files ------------------------------------------------------------------------------------------------------ */

static int file_open(void *ctx, const char *path, unsigned access, rbio_create create, rbio_share share, void **handle)
{
    (void)ctx;

    if(is_directory(path)) return RB_ERR_PATH_FILE_ACCESS;

    unsigned flags = access == (RBIO_ACCESS_READ | RBIO_ACCESS_WRITE) ? DOS64_OPEN_READ_WRITE
                     : access & RBIO_ACCESS_WRITE                     ? DOS64_OPEN_WRITE
                                                                      : DOS64_OPEN_READ;

    if(create == RBIO_OPEN_ALWAYS) flags |= DOS64_OPEN_CREATE;

    if(create == RBIO_CREATE) flags |= DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE;

    switch(share)
    {
        case RBIO_SHARE_DENY_NONE:
            flags |= DOS64_OPEN_SHARE_DENY_NONE;
            break;
        case RBIO_SHARE_DENY_READ:
            flags |= DOS64_OPEN_SHARE_DENY_READ;
            break;
        case RBIO_SHARE_DENY_WRITE:
            flags |= DOS64_OPEN_SHARE_DENY_WRITE;
            break;
        case RBIO_SHARE_DENY_ALL:
            flags |= DOS64_OPEN_SHARE_DENY_ALL;
            break;
        default:
            break;
    }

    // The program's files are its own: SHELL's commands do not get them.
    int64_t h = dos64_open(path, flags | DOS64_OPEN_NO_INHERIT, 0);

    if(h < 0) return error(h);

    *handle = TO_PTR(h);
    return RB_OK;
}

static int file_close(void *ctx, void *handle)
{
    (void)ctx;
    int64_t r = dos64_close(TO_HANDLE(handle));

    return r < 0 ? error(r) : RB_OK;
}

static int file_read(void *ctx, void *handle, uint64_t pos, void *buf, size_t len, size_t *got)
{
    (void)ctx;
    int64_t h = TO_HANDLE(handle), r = dos64_seek(h, (int64_t)pos, DOS64_SEEK_SET);

    *got = 0;

    if(r < 0) return error(r);

    while(*got < len)
    {
        r = dos64_read(h, (uint8_t *)buf + *got, len - *got);

        if(r < 0) return error(r);

        if(r == 0) break;

        *got += (size_t)r;
    }

    return RB_OK;
}

static int file_write(void *ctx, void *handle, uint64_t pos, const void *buf, size_t len)
{
    (void)ctx;
    int64_t h = TO_HANDLE(handle), r = dos64_seek(h, (int64_t)pos, DOS64_SEEK_SET);

    if(r < 0) return error(r);

    r = dos64_write(h, buf, len);

    if(r < 0) return error(r);

    return (size_t)r < len ? RB_ERR_DISK_FULL : RB_OK;
}

static int file_size(void *ctx, void *handle, uint64_t *size)
{
    (void)ctx;
    dos64_file_info info;
    int64_t         r = dos64_handle_info(TO_HANDLE(handle), &info);

    if(r < 0) return error(r);

    *size = info.size;
    return RB_OK;
}

static int file_lock(void *ctx, void *handle, uint64_t pos, uint64_t len, bool lock)
{
    (void)ctx;
    int64_t r = dos64_lock(TO_HANDLE(handle), pos, len, lock ? DOS64_LOCK_RANGE : DOS64_UNLOCK_RANGE);

    return r < 0 ? RB_ERR_PERMISSION_DENIED : RB_OK;
}

static int file_full_path(void *ctx, const char *path, char *out, size_t size)
{
    (void)ctx;
    int64_t r = dos64_truename(path, out, size);

    if(r < 0) return error(r);

    // One spelling for every case DOS64 takes.
    for(char *p = out; *p; p++) *p = (char)toupper((unsigned char)*p);

    return RB_OK;
}

/* ---- Directories ------------------------------------------------------------------------------------------------ */

static int dir_remove(void *ctx, const char *path)
{
    (void)ctx;

    if(is_directory(path)) return RB_ERR_FILE_NOT_FOUND;

    int64_t r = dos64_delete(path);

    return r < 0 ? error(r) : RB_OK;
}

static int dir_rename(void *ctx, const char *from, const char *to)
{
    (void)ctx;

    if(dos64_get_attributes(to) >= 0) return RB_ERR_FILE_ALREADY_EXISTS;

    int64_t r = dos64_rename(from, to);

    return r < 0 ? error(r) : RB_OK;
}

static int dir_mkdir(void *ctx, const char *path)
{
    (void)ctx;
    int64_t r = dos64_mkdir(path);

    return r < 0 ? error(r) : RB_OK;
}

static int dir_rmdir(void *ctx, const char *path)
{
    (void)ctx;
    int64_t r = dos64_rmdir(path);

    return r < 0 ? error(r) : RB_OK;
}

static int dir_chdir(void *ctx, const char *path)
{
    (void)ctx;
    int64_t r = dos64_chdir(path);

    return r < 0 ? error(r) : RB_OK;
}

static int dir_getcwd(void *ctx, char drive, char *out, size_t size)
{
    (void)ctx;
    int64_t r = dos64_getcwd(drive ? toupper((unsigned char)drive) - 'A' + 1 : 0, out, size);

    return r < 0 ? error(r) : RB_OK;
}

static int dir_free_space(void *ctx, char drive, uint64_t *bytes)
{
    (void)ctx;
    dos64_drive_info info;
    int64_t          r = dos64_get_drive_info(drive ? toupper((unsigned char)drive) - 'A' + 1 : 0, &info);

    if(r < 0) return error(r);

    *bytes = info.free_clusters * info.cluster_size;
    return RB_OK;
}

static void entry(const dos64_find_data *data, rbio_dirent *out)
{
    snprintf(out->name, sizeof(out->name), "%s", data->name[0] ? data->name : data->short_name);
    out->directory = data->info.attributes & DOS64_ATTR_DIRECTORY;
    out->size      = data->info.size;
}

static int dir_find_first(void *ctx, const char *pattern, void **search, rbio_dirent *out)
{
    (void)ctx;
    dos64_find_data data;
    int64_t         r = dos64_find_first(pattern, DOS64_ATTR_DIRECTORY, &data);

    if(r < 0) return r == -DOS64_E_NO_MORE_FILES ? RB_ERR_FILE_NOT_FOUND : error(r);

    *search = TO_PTR(r);
    entry(&data, out);
    return RB_OK;
}

static int dir_find_next(void *ctx, void *search, rbio_dirent *out)
{
    (void)ctx;
    dos64_find_data data;
    int64_t         r = dos64_find_next(TO_HANDLE(search), &data);

    if(r < 0) return r == -DOS64_E_NO_MORE_FILES ? RB_ERR_FILE_NOT_FOUND : error(r);

    entry(&data, out);
    return RB_OK;
}

static void dir_find_close(void *ctx, void *search)
{
    (void)ctx;
    dos64_find_close(TO_HANDLE(search));
}

/* ---- SHELL ------------------------------------------------------------------------------------------------------ */

/**
 * After SHELL and CONS:, the console's text page takes what DOS64 wrote on the screen, as QBasic's was that screen;
 * after SHELL its cursor too.
 */
static void take_screen(rbd_host *h, bool cursor)
{
    rbs_console     *c = h->console;
    dos64_video_mode mode;

    if(!c || c->mode != 0 || dos64_video_get_mode(&mode) < 0 || mode.graphics || mode.columns != c->cols) return;

    uint8_t *page = c->vram + (size_t)c->visual_page * c->page_size;
    uint16_t cells[80];
    int      rows = mode.rows < c->rows ? mode.rows : c->rows;

    for(int r = 0; r < rows; r++)
    {
        if(dos64_video_read_cells((unsigned)r, 0, cells, (size_t)c->cols) < 0) return;

        for(int col = 0; col < c->cols; col++)
        {
            page[((size_t)r * c->cols + col) * 2]     = (uint8_t)cells[col];
            page[((size_t)r * c->cols + col) * 2 + 1] = (uint8_t)(cells[col] >> 8);
        }
    }

    unsigned row, col;

    if(cursor && dos64_video_get_cursor(0, &row, &col, NULL) >= 0)
    {
        c->cursor_row[c->visual_page] = (int)row + 1;
        c->cursor_col[c->visual_page] = (int)col + 1;
    }
}

static int shell(void *ctx, const char *command, const char *environment)
{
    rbd_host   *h       = ctx;
    const char *comspec = getenv("COMSPEC");
    char       *line    = malloc(strlen(command) + 4);

    if(!line) return RB_ERR_OUT_OF_MEMORY;

    if(command[0])
        sprintf(line, "/C %s", command);
    else
        line[0] = 0;

    // The command starts on the program's screen, and a new mode it sets is set again for the program.
    rbd_show(h);

    // The command inherits the program's environment, as ENVIRON left it.
    int64_t r = dos64_exec(comspec && comspec[0] ? comspec : "C:\\COMMAND.COM", line, environment, 0);

    free(line);
    take_screen(h, true);
    h->map = NULL;
    rbd_show(h);

    return r < 0 ? RB_ERR_FILE_NOT_FOUND : RB_OK;
}

/* ---- Devices ---------------------------------------------------------------------------------------------------- */

static int screen_write(void *ctx, const uint8_t *data, size_t len)
{
    rbd_host *h = ctx;

    if(!h->console) return RB_ERR_DEVICE_UNAVAILABLE;

    rbs_write(h->console, data, len);
    return RB_OK;
}

static int screen_width(void *ctx)
{
    rbd_host *h = ctx;

    return h->console ? h->console->cols : 80;
}

static int console_write(void *ctx, const uint8_t *data, size_t len)
{
    rbd_host *h       = ctx;
    bool      console = dos64_is_console(DOS64_STDOUT);

    // In a graphics mode the text goes on the console's page, as PRINT puts it.
    if(console && (!h->console || h->console->mode != 0)) return screen_write(ctx, data, len);

    // Standard output, at the console's cursor when it is the screen: as on QBasic, the text shows and stays on the
    // page, and the program's own cursor does not move.
    if(console) rbd_show(h);

    int64_t r = dos64_write(DOS64_STDOUT, data, len);

    if(console) take_screen(h, false);

    return r < 0 ? error(r) : RB_OK;
}

static int keyboard_read(void *ctx, uint8_t *c)
{
    // Ctrl+Break does not end a read of KYBD: the program stops after it.
    int key = rbd_wait_key(ctx);

    while(key == RBS_KEY_BREAK) key = rbd_wait_key(ctx);

    *c = key & RBS_KEY_EXT ? 0 : (uint8_t)key;
    return RB_OK;
}

static int device_open(const char *name, unsigned flags, void **handle)
{
    int64_t h = dos64_open(name, flags | DOS64_OPEN_NO_INHERIT, 0);

    if(h < 0) return RB_ERR_DEVICE_UNAVAILABLE;

    *handle = TO_PTR(h);
    return RB_OK;
}

static int device_write(void *handle, const uint8_t *data, size_t len)
{
    int64_t r = dos64_write(TO_HANDLE(handle), data, len);

    if(r < 0) return r == -DOS64_E_NOT_READY ? RB_ERR_DEVICE_TIMEOUT : RB_ERR_DEVICE_FAULT;

    return (size_t)r < len ? RB_ERR_DEVICE_TIMEOUT : RB_OK;
}

static int device_close(void *ctx, void *handle)
{
    (void)ctx;
    dos64_close(TO_HANDLE(handle));
    return RB_OK;
}

static int printer_open(void *ctx, int port, void **handle)
{
    (void)ctx;
    char                name[] = "LPT1";
    dos64_port_settings settings;

    // DOS64 opens LPT1 to LPT3 whether their ports are there or not; QBasic finds the port missing from the BIOS's
    // table and fails with Device unavailable, unless MODE sent its output to a serial port.
    if(dos64_port_get(DOS64_PORT_LPT1 + (unsigned)port - 1, &settings) < 0 || (!settings.present && !settings.redirect))
        return RB_ERR_DEVICE_UNAVAILABLE;

    name[3] = (char)('0' + port);
    return device_open(name, DOS64_OPEN_WRITE, handle);
}

static int printer_write(void *ctx, void *handle, const uint8_t *data, size_t len)
{
    (void)ctx;
    return device_write(handle, data, len);
}

/** A serial port opened: its handle and its number. */
typedef struct
{
    int64_t  handle;
    unsigned port;
    uint32_t buffer;
} com_port;

static int com_open(void *ctx, int port, const rbio_com_options *o, void **handle)
{
    (void)ctx;
    dos64_port_settings settings;
    unsigned            number = DOS64_PORT_COM1 + (unsigned)port - 1;

    if(dos64_port_get(number, &settings) < 0 || !settings.present) return RB_ERR_DEVICE_UNAVAILABLE;

    settings.baud        = o->speed;
    settings.data_bits   = o->data;
    settings.stop_halves = (uint8_t)(o->stop * 2);
    settings.parity      = o->parity == 'E'   ? DOS64_PARITY_EVEN
                           : o->parity == 'O' ? DOS64_PARITY_ODD
                           : o->parity == 'M' ? DOS64_PARITY_MARK
                           : o->parity == 'S' ? DOS64_PARITY_SPACE
                                              : DOS64_PARITY_NONE;
    settings.rts         = o->rs ? DOS64_SIGNAL_OFF : DOS64_SIGNAL_ON;
    settings.dtr         = DOS64_SIGNAL_ON;
    // CS and DS: output waits for CTS and DSR, as QBasic's did unless they were given as 0.
    settings.flow        = (uint8_t)((o->cs ? DOS64_FLOW_OCTS : 0) | (o->ds ? DOS64_FLOW_ODSR : 0));
    settings.retry       = DOS64_RETRY_NONE;
    settings.timeout     = (uint16_t)((o->cs > o->ds ? o->cs : o->ds) / 1000 + 1);

    if(dos64_port_set(number, &settings) < 0) return RB_ERR_DEVICE_UNAVAILABLE;

    com_port *p = malloc(sizeof(*p));

    if(!p) return RB_ERR_OUT_OF_MEMORY;

    char name[] = "COM1";

    name[3]   = (char)('0' + port);
    p->handle = dos64_open(name, DOS64_OPEN_READ_WRITE | DOS64_OPEN_NO_INHERIT, 0);
    p->port   = number;
    p->buffer = o->rb;

    if(p->handle < 0)
    {
        free(p);
        return RB_ERR_DEVICE_UNAVAILABLE;
    }

    *handle = p;
    return RB_OK;
}

static int com_status(void *ctx, void *handle, size_t *waiting, size_t *room)
{
    (void)ctx;
    com_port           *p = handle;
    dos64_port_settings settings;

    if(dos64_port_get(p->port, &settings) < 0) return RB_ERR_DEVICE_IO;

    *waiting = settings.unread;
    *room    = settings.unread < p->buffer ? p->buffer - settings.unread : 0;
    return RB_OK;
}

static int com_read(void *ctx, void *handle, uint8_t *buf, size_t len, size_t *got)
{
    com_port *p = handle;
    size_t    waiting, room;
    int       err = com_status(ctx, handle, &waiting, &room);

    *got = 0;

    if(err) return err;

    if(waiting < len) len = waiting;

    if(!len) return RB_OK;

    int64_t r = dos64_read(p->handle, buf, len);

    if(r < 0) return RB_ERR_DEVICE_IO;

    *got = (size_t)r;
    return RB_OK;
}

static int com_write(void *ctx, void *handle, const uint8_t *data, size_t len)
{
    (void)ctx;
    com_port *p = handle;

    return device_write(TO_PTR(p->handle), data, len);
}

static int com_close(void *ctx, void *handle)
{
    (void)ctx;
    com_port *p = handle;

    dos64_close(p->handle);
    free(p);
    return RB_OK;
}

const rbio_host rbd_io = {
    .open          = file_open,
    .close         = file_close,
    .read          = file_read,
    .write         = file_write,
    .size          = file_size,
    .lock          = file_lock,
    .full_path     = file_full_path,
    .remove        = dir_remove,
    .rename        = dir_rename,
    .mkdir         = dir_mkdir,
    .rmdir         = dir_rmdir,
    .chdir         = dir_chdir,
    .getcwd        = dir_getcwd,
    .free_space    = dir_free_space,
    .find_first    = dir_find_first,
    .find_next     = dir_find_next,
    .find_close    = dir_find_close,
    .shell         = shell,
    .screen_write  = screen_write,
    .screen_width  = screen_width,
    .console_write = console_write,
    .keyboard_read = keyboard_read,
    .printer_open  = printer_open,
    .printer_write = printer_write,
    .printer_close = device_close,
    .com_open      = com_open,
    .com_read      = com_read,
    .com_write     = com_write,
    .com_status    = com_status,
    .com_close     = com_close,
};