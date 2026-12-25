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
 * @file system.c
 * @brief QEMUGA's system calls: what the agent's requests do on DOS64, through libdos64 (D401).
 *
 * guest-exec's programs run through COMMAND.COM /C, from the resident part's hook, as SCHEDULER runs its events: the
 * program in front waits meanwhile. What they read and what is kept of what they write go through files in TEMP's
 * folder, or the root of C:, which the agent's own standard handles are redirected to while the program runs, and
 * which are deleted afterwards.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>

#include "system.h"

static void send(void *context, const void *data, size_t length)
{
    qga_transport *t    = context;
    const uint8_t *from = data;

    while(length)
    {
        int64_t n = dos64_write(t->handle, from, length);

        // A host that takes nothing loses the rest of the answer, as a serial line without a listener would.
        if(n <= 0)
        {
            t->lost += length;
            return;
        }

        from += n;
        length -= (size_t)n;
        t->sent += (uint64_t)n;
    }
}

static void version(void *context, char *text, size_t size)
{
    (void)context;

    int64_t v = dos64_version(NULL);

    snprintf(text, size, "%u.%u.%u", (unsigned)(v >> 16 & 0xFF), (unsigned)(v >> 8 & 0xFF), (unsigned)(v & 0xFF));
}

static void host_name(void *context, char *text, size_t size)
{
    (void)context;

    if(dos64_get_host_name(text, size) < 0) snprintf(text, size, "DOS64");
}

static int64_t utc(void *context)
{
    (void)context;
    return dos64_get_utc();
}

static int64_t set_utc(void *context, int64_t microseconds)
{
    (void)context;
    return dos64_set_utc(microseconds);
}

static void time_zone(void *context, char *abbreviation, size_t size, int32_t *offset)
{
    (void)context;

    dos64_time_zone zone = {.size = sizeof(zone)};

    if(dos64_time_zone_info(&zone) < 0)
    {
        snprintf(abbreviation, size, "UTC");
        *offset = 0;
        return;
    }

    snprintf(abbreviation, size, "%s", zone.abbreviation);
    *offset = zone.offset;
}

static void power(void *context, int mode)
{
    (void)context;
    dos64_log("qemuga", mode == QGA_REBOOT ? "guest-shutdown: restarting" : "guest-shutdown: switching off");

    if(mode == QGA_REBOOT)
        dos64_reboot();
    else
        dos64_power_off();
}

static int64_t open_file(void *context, const char *path, unsigned flags)
{
    (void)context;

    unsigned mode = DOS64_OPEN_NO_INHERIT | DOS64_OPEN_SHARE_DENY_NONE;

    if((flags & QGA_OPEN_READ) && (flags & QGA_OPEN_WRITE))
        mode |= DOS64_OPEN_READ_WRITE;
    else if(flags & QGA_OPEN_WRITE)
        mode |= DOS64_OPEN_WRITE;
    else
        mode |= DOS64_OPEN_READ;

    if(flags & QGA_OPEN_CREATE) mode |= DOS64_OPEN_CREATE;

    if(flags & QGA_OPEN_TRUNCATE) mode |= DOS64_OPEN_TRUNCATE;

    if(flags & QGA_OPEN_APPEND) mode |= DOS64_OPEN_APPEND;

    return dos64_open(path, mode, 0);
}

static int64_t read_file(void *context, int64_t handle, void *buffer, size_t length)
{
    (void)context;
    return dos64_read(handle, buffer, length);
}

static int64_t write_file(void *context, int64_t handle, const void *buffer, size_t length)
{
    (void)context;
    return dos64_write(handle, buffer, length);
}

static int64_t seek_file(void *context, int64_t handle, int64_t offset, int whence)
{
    (void)context;
    return dos64_seek(handle, offset, whence == 0 ? DOS64_SEEK_SET : whence == 1 ? DOS64_SEEK_CURRENT : DOS64_SEEK_END);
}

static int64_t flush_file(void *context, int64_t handle)
{
    (void)context;
    return dos64_flush(handle);
}

static int64_t close_file(void *context, int64_t handle)
{
    (void)context;
    return dos64_close(handle);
}

static bool drive(void *context, unsigned index, qga_drive *info)
{
    (void)context;

    dos64_drive_info d;

    memset(&d, 0, sizeof(d));

    if(dos64_get_drive_info((int)index + 1, &d) < 0 || !d.filesystem[0]) return false;

    snprintf(info->filesystem, sizeof(info->filesystem), "%s", d.filesystem);
    info->total = d.clusters * d.cluster_size;
    info->free  = d.free_clusters * d.cluster_size;
    return true;
}

static bool interface(void *context, unsigned index, qga_interface *info)
{
    (void)context;

    dos64_net_interface n = {.size = sizeof(n)};

    if(dos64_net_interface_info(index, &n) < 0) return false;

    snprintf(info->name, sizeof(info->name), "%s", n.name);
    memcpy(info->mac, n.mac, sizeof(info->mac));
    info->address    = n.address;
    info->netmask    = n.netmask;
    info->rx_bytes   = n.rx_bytes;
    info->rx_packets = n.rx_packets;
    info->rx_dropped = n.rx_dropped;
    info->tx_bytes   = n.tx_bytes;
    info->tx_packets = n.tx_packets;
    info->tx_errors  = n.tx_errors;
    return true;
}

/** The path of the agent's file @p name in TEMP's folder, or C:\'s. */
static void temp_path(char *path, size_t size, const char *name)
{
    const char *temp = getenv("TEMP");

    if(!temp || !*temp) temp = getenv("TMP");

    if(!temp || !*temp) temp = "C:\\";

    size_t n = strlen(temp);

    snprintf(path, size, "%s%s%s", temp, temp[n - 1] == '\\' ? "" : "\\", name);
}

/** Reads what the program wrote to @p path, QGA_OUTPUT_MAX bytes at most, and deletes it. */
static void take_output(const char *path, uint8_t *out, size_t *length, bool *truncated)
{
    int64_t handle = dos64_open(path, DOS64_OPEN_READ | DOS64_OPEN_NO_INHERIT, 0);

    *length    = 0;
    *truncated = false;

    if(handle >= 0)
    {
        int64_t n;

        while(*length < QGA_OUTPUT_MAX && (n = dos64_read(handle, out + *length, QGA_OUTPUT_MAX - *length)) > 0)
            *length += (size_t)n;

        uint8_t more;

        *truncated = dos64_read(handle, &more, 1) > 0;
        dos64_close(handle);
    }

    dos64_delete(path);
}

/** Makes standard handle @p target refer to @p handle's file, keeping the old one in *@p saved. */
static void redirect(int64_t handle, int64_t target, int64_t *saved)
{
    *saved = dos64_duplicate(target);
    dos64_redirect(handle, target);
}

static void restore(int64_t target, int64_t saved)
{
    if(saved < 0) return;

    dos64_redirect(saved, target);
    dos64_close(saved);
}

static int64_t exec(void *context, qga_exec *e)
{
    (void)context;

    char        in_path[160], out_path[160], err_path[160], line[QGA_COMMAND_MAX + 4];
    const char *comspec = getenv("COMSPEC");
    int64_t     in = -1, out = -1, err = -1, saved_in = -1, saved_out = -1, saved_err = -1;

    if(!comspec || !*comspec) comspec = "C:\\COMMAND.COM";

    temp_path(in_path, sizeof(in_path), "QEMUGA.IN");
    temp_path(out_path, sizeof(out_path), "QEMUGA.OUT");
    temp_path(err_path, sizeof(err_path), "QEMUGA.ERR");

    if(e->input)
    {
        int64_t h = dos64_create(in_path, 0);

        if(h >= 0)
        {
            dos64_write(h, e->input, e->input_length);
            dos64_close(h);
            in = dos64_open(in_path, DOS64_OPEN_READ, 0);
        }
    }
    else
        in = dos64_open("NUL", DOS64_OPEN_READ, 0);

    if(e->capture_out) out = dos64_create(out_path, 0);

    if(e->capture_err && !e->merge) err = dos64_create(err_path, 0);

    if(in >= 0) redirect(in, 0, &saved_in);

    if(out >= 0) redirect(out, 1, &saved_out);

    if(err >= 0)
        redirect(err, 2, &saved_err);
    else if(e->merge && out >= 0)
        redirect(out, 2, &saved_err);

    snprintf(line, sizeof(line), "/C %s", e->command);
    dos64_log("qemuga", "guest-exec");

    int64_t result = dos64_exec(comspec, line, e->environment, 0);

    restore(0, saved_in);
    restore(1, saved_out);
    restore(2, saved_err);

    if(in >= 0) dos64_close(in);

    if(out >= 0) dos64_close(out);

    if(err >= 0) dos64_close(err);

    if(e->input) dos64_delete(in_path);

    if(e->capture_out) take_output(out_path, e->out, &e->out_length, &e->out_truncated);

    if(e->capture_err && !e->merge) take_output(err_path, e->err, &e->err_length, &e->err_truncated);

    if(result < 0) return result;

    e->exit_code = (int)(result & 0xFF);
    return 0;
}

void qga_system_init(qga_system *system, qga_transport *transport)
{
    *system = (qga_system){
        .context   = transport,
        .send      = send,
        .version   = version,
        .host_name = host_name,
        .utc       = utc,
        .set_utc   = set_utc,
        .time_zone = time_zone,
        .power     = power,
        .open      = open_file,
        .read      = read_file,
        .write     = write_file,
        .seek      = seek_file,
        .flush     = flush_file,
        .close     = close_file,
        .drive     = drive,
        .interface = interface,
        .exec      = exec,
    };
}