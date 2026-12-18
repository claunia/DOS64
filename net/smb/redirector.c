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
 * @file redirector.c
 * @brief The SMB redirector: servers' shares as drive letters, with lib/smb's client over the kernel's TCP (D131).
 *
 * Each drive has a connection of its own: a TCP connection to the server's port 445, an SMB2 session as the user
 * given, and the share's tree, made a volume by smbfs. The volume goes when the drive is disconnected, or when the
 * last file open on it closes after a forced disconnection; the connection goes with it. A connection that fails
 * leaves the drive, whose operations then fail as a drive that is not ready.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/syscalls.h>
#include <smb/smbfs.h>

#include "core/ipstack.h"
#include "core/log.h"
#include "core/syscall.h"
#include "core/work.h"
#include "dev/random.h"
#include "dev/rtc.h"
#include "dev/timer.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "mm/kheap.h"

#define CONNECTIONS 26
#define SMB_PORT    445
#define CONNECT_MS  10000
#define TRANSFER_MS 30000  ///< Without progress, a connection is taken for lost.

typedef struct
{
    bool          used;
    int           drive;
    int           tcp;
    smb_client   *client;
    uint32_t      tree;
    smb_transport transport;
    char          unc[260];
    char          user[64];
} connection;

static connection connections[CONNECTIONS];

/** NET LOGON's user, for the NET USE calls that name none. */
static struct
{
    char user[64];
    char password[128];
    char domain[64];
} logon;

static net_tcp_conn *tcp_of(connection *c)
{
    net_stack *s = ipstack_stack();

    return c->tcp >= 0 && s->tcp[c->tcp].used ? &s->tcp[c->tcp] : NULL;
}

static bool transport_send(void *context, const void *data, size_t length)
{
    connection    *c     = context;
    const uint8_t *p     = data;
    uint64_t       until = timer_ticks() + TRANSFER_MS;

    while(length)
    {
        net_tcp_conn *t = tcp_of(c);

        if(!t || t->state == TCP_CLOSED || timer_ticks() >= until) return false;

        int n = net_tcp_send(ipstack_stack(), c->tcp, p, length);

        if(n < 0) return false;

        if(n == 0)
        {
            kernel_wait();
            continue;
        }

        p += n;
        length -= (size_t)n;
        until = timer_ticks() + TRANSFER_MS;
    }

    return true;
}

static bool transport_receive(void *context, void *data, size_t length)
{
    connection *c     = context;
    uint8_t    *p     = data;
    uint64_t    until = timer_ticks() + TRANSFER_MS;

    while(length)
    {
        int n = net_tcp_receive(ipstack_stack(), c->tcp, p, length);

        if(n == 0) return false;  // The server closed the connection.

        if(n < 0)
        {
            net_tcp_conn *t = tcp_of(c);

            if(!t || t->state == TCP_CLOSED || timer_ticks() >= until) return false;

            kernel_wait();
            continue;
        }

        p += n;
        length -= (size_t)n;
        until = timer_ticks() + TRANSFER_MS;
    }

    return true;
}

static void transport_random(void *context, void *buffer, size_t length)
{
    (void)context;
    random_bytes(buffer, length);
}

static uint64_t transport_filetime(void *context)
{
    (void)context;

    rtc_time now;
    fs_time  time = {0};

    if(rtc_get(&now)) time = (fs_time){now.year, now.month, now.day, now.hour, now.minute, now.second, 0};

    return smbfs_filetime(NULL, &time);
}

static uint64_t milliseconds(void) { return timer_ticks(); }

/** Ends a connection: the tree, the session and the TCP connection, gracefully when they still work. */
static void end(connection *c)
{
    if(c->client)
    {
        if(c->client->connected)
        {
            smb_tree_disconnect(c->client, c->tree);
            smb_disconnect(c->client);
        }

        kfree(c->client);
    }

    if(c->tcp >= 0) net_tcp_close(ipstack_stack(), c->tcp);

    base_memset(c, 0, sizeof(*c));
}

/** The volume was unmounted: its connection goes. */
static void unmounted(void *context) { end(context); }

static int64_t error_of(smb_status status)
{
    switch(status)
    {
        case SMB_STATUS_LOGON_FAILURE:
        case SMB_STATUS_ACCESS_DENIED:
            return SYSCALL_ERROR(DOS64_E_NETWORK_ACCESS_DENIED);
        case SMB_STATUS_BAD_NETWORK_NAME:
            return SYSCALL_ERROR(DOS64_E_BAD_NETWORK_NAME);
        case SMB_STATUS_NOT_SUPPORTED:
            return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);
        default:
            return SYSCALL_ERROR(DOS64_E_BAD_NETWORK_PATH);
    }
}

/** Splits "\\\\server\\share" at the server's end: false unless it is one, with nothing after the share. */
static bool parse_unc(const char *unc, char *server, size_t size, const char **share)
{
    if((unc[0] != '\\' && unc[0] != '/') || (unc[1] != '\\' && unc[1] != '/')) return false;

    const char *start = unc + 2, *end = start;

    while(*end && *end != '\\' && *end != '/') end++;

    if(end == start || !*end || (size_t)(end - start) >= size) return false;

    base_memcpy(server, start, (size_t)(end - start));
    server[end - start] = '\0';
    *share              = end + 1;

    // The share's name, without a path below it.
    if(!**share) return false;

    for(const char *p = *share; *p; p++)
        if(*p == '\\' || *p == '/') return false;

    return true;
}

/** Opens a TCP connection to the server's port 445 for @p c: 0, or a negated DOS64_E_* code. */
static int64_t connect_server(connection *c, const char *server)
{
    uint32_t   address, next_hop;
    net_stack *s = ipstack_stack();

    *c           = (connection){.used = true, .drive = -1, .tcp = -1};
    c->transport = (smb_transport){transport_send, transport_receive, transport_random, transport_filetime, c};

    if(ipstack_resolve(server, &address, 1) != 1 || net_route(s, address, &next_hop) < 0)
        return SYSCALL_ERROR(DOS64_E_BAD_NETWORK_PATH);

    if((c->tcp = net_tcp_connect(s, address, SMB_PORT)) < 0) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    for(uint64_t until = timer_ticks() + CONNECT_MS; tcp_of(c) && tcp_of(c)->state == TCP_SYN_SENT;)
    {
        if(timer_ticks() >= until) break;

        kernel_wait();
    }

    if(!tcp_of(c) || tcp_of(c)->state != TCP_ESTABLISHED)
    {
        klog("smb", "cannot connect to %s, port %u", server, SMB_PORT);
        return SYSCALL_ERROR(DOS64_E_BAD_NETWORK_PATH);
    }

    if((c->client = kmalloc(sizeof(smb_client))) == NULL) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    return 0;
}

static int64_t sys_use(syscall_frame *frame)
{
    dos64_net_use use;
    int64_t       r = user_read(&use, (void *)SYSCALL_ARG0(frame), sizeof(uint32_t));

    if(r < 0) return r;

    if(use.size < sizeof(use)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if((r = user_read(&use, (void *)SYSCALL_ARG0(frame), sizeof(use))) < 0) return r;

    use.unc[sizeof(use.unc) - 1]           = '\0';
    use.user[sizeof(use.user) - 1]         = '\0';
    use.password[sizeof(use.password) - 1] = '\0';
    use.domain[sizeof(use.domain) - 1]     = '\0';

    char        server[256], unc[260];
    const char *share;

    if(!parse_unc(use.unc, server, sizeof(server), &share)) return SYSCALL_ERROR(DOS64_E_BAD_NETWORK_PATH);

    int index = use.drive ? use.drive - 1 : -1;

    if(index >= DRIVE_COUNT || (index >= 0 && drives_get(index))) return SYSCALL_ERROR(DOS64_E_ALREADY_ASSIGNED);

    connection *c = NULL;

    for(int i = 0; i < CONNECTIONS && !c; i++)
        if(!connections[i].used) c = &connections[i];

    if(!c) return SYSCALL_ERROR(DOS64_E_TOO_MANY_OPEN);

    // Without a user, NET LOGON's, with its password unless one is given.
    if(!use.user[0] && logon.user[0])
    {
        base_strlcpy(use.user, logon.user, sizeof(use.user));
        base_strlcpy(use.domain, logon.domain, sizeof(use.domain));

        if(!use.password[0]) base_strlcpy(use.password, logon.password, sizeof(use.password));
    }

    // The server's port 445, then the session and the tree.
    if((r = connect_server(c, server)) < 0)
    {
        end(c);
        return r;
    }

    base_strlcpy(c->user, use.user, sizeof(c->user));

    smb_status status = smb_connect(c->client, &c->transport, use.user, use.domain, use.password, ipstack_host_name());

    base_memset(use.password, 0, sizeof(use.password));

    // The tree is named as the user wrote it, with backslashes.
    base_snprintf(unc, sizeof(unc), "\\\\%s\\%s", server, share);

    if(status == SMB_STATUS_SUCCESS) status = smb_tree_connect(c->client, unc, &c->tree);

    if(status != SMB_STATUS_SUCCESS)
    {
        klog("smb", "%s: refused, status %08x", unc, status);
        end(c);
        return error_of(status);
    }

    smbfs_host host = {kmalloc, kfree, milliseconds, NULL, NULL, unmounted, c};
    fs_volume *volume;

    if(smbfs_mount(c->client, c->tree, share, &host, &volume) != FS_OK)
    {
        end(c);
        return SYSCALL_ERROR(DOS64_E_NO_MEMORY);
    }

    if((index = drives_add_network(index, unc)) < 0)
    {
        // The volume's unmounting ends the connection.
        fs_unmount(volume);
        return SYSCALL_ERROR(DOS64_E_ALREADY_ASSIGNED);
    }

    vfs_add_network(index, volume);
    c->drive = index;
    base_strlcpy(c->unc, unc, sizeof(c->unc));
    klog("smb", "%c: is %s, dialect %04x, %s", 'A' + index, unc, c->client->dialect,
         c->client->guest ? "as a guest"
         : c->user[0]     ? c->user
                          : "anonymously");
    return index + 1;
}

static connection *connection_of(int drive)
{
    for(int i = 0; i < CONNECTIONS; i++)
        if(connections[i].used && connections[i].drive == drive) return &connections[i];

    return NULL;
}

static int64_t sys_unuse(syscall_frame *frame)
{
    int          index = (int)SYSCALL_ARG0(frame) - 1;
    const drive *d     = index >= 0 && index < DRIVE_COUNT ? drives_get(index) : NULL;

    if(!d || d->kind != DRIVE_NETWORK) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    connection *c = connection_of(index);

    // Unmounting the volume, now or when its last file is closed, ends the connection.
    if(vfs_remove_network(index, SYSCALL_ARG1(frame) != 0) != FS_OK) return SYSCALL_ERROR(DOS64_E_SHARING_VIOLATION);

    if(c && c->drive == index) c->drive = -1;

    drives_remove_network(index);
    return 0;
}

static int64_t sys_use_info(syscall_frame *frame)
{
    uint64_t wanted = SYSCALL_ARG0(frame), n = 0;

    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        const drive *d = drives_get(i);

        if(!d || d->kind != DRIVE_NETWORK || n++ != wanted) continue;

        connection        *c    = connection_of(i);
        dos64_net_use_info info = {.size = sizeof(info), .drive = (uint8_t)(i + 1)};
        uint32_t           size;
        int64_t            r = user_read(&size, (void *)SYSCALL_ARG1(frame), sizeof(size));

        if(r < 0) return r;

        if(size < sizeof(size)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

        base_strlcpy(info.unc, d->path, sizeof(info.unc));

        if(c && c->client)
        {
            base_strlcpy(info.user, c->user, sizeof(info.user));
            info.guest     = c->client->guest;
            info.connected = c->client->connected;
            info.dialect   = c->client->dialect;
        }

        return user_write((void *)SYSCALL_ARG1(frame), &info, size < sizeof(info) ? size : sizeof(info));
    }

    return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
}

/** Reads the caller's dos64_net_use, its strings ended. */
static int64_t read_use(void *user, dos64_net_use *use)
{
    int64_t r = user_read(use, user, sizeof(uint32_t));

    if(r < 0) return r;

    if(use->size < sizeof(*use)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if((r = user_read(use, user, sizeof(*use))) < 0) return r;

    use->unc[sizeof(use->unc) - 1]           = '\0';
    use->user[sizeof(use->user) - 1]         = '\0';
    use->password[sizeof(use->password) - 1] = '\0';
    use->domain[sizeof(use->domain) - 1]     = '\0';
    return 0;
}

static int64_t sys_logon(syscall_frame *frame)
{
    dos64_net_use use;
    int64_t       r = read_use((void *)SYSCALL_ARG0(frame), &use);

    if(r < 0) return r;

    base_strlcpy(logon.user, use.user, sizeof(logon.user));
    base_strlcpy(logon.password, use.password, sizeof(logon.password));
    base_strlcpy(logon.domain, use.domain, sizeof(logon.domain));
    base_memset(use.password, 0, sizeof(use.password));
    return 0;
}

static int64_t sys_logoff(syscall_frame *frame)
{
    // Every drive goes, or none: files open on one keep them all, unless forced.
    if(!SYSCALL_ARG0(frame))
        for(int i = 0; i < DRIVE_COUNT; i++)
            if(drives_get(i) && drives_get(i)->kind == DRIVE_NETWORK && vfs_network_busy(i))
                return SYSCALL_ERROR(DOS64_E_SHARING_VIOLATION);

    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        const drive *d = drives_get(i);

        if(!d || d->kind != DRIVE_NETWORK) continue;

        connection *c = connection_of(i);

        vfs_remove_network(i, true);

        if(c && c->drive == i) c->drive = -1;

        drives_remove_network(i);
    }

    base_memset(&logon, 0, sizeof(logon));
    return 0;
}

static int64_t sys_who(syscall_frame *frame)
{
    dos64_net_use use;
    int64_t       r = read_use((void *)SYSCALL_ARG0(frame), &use);

    if(r < 0) return r;

    base_strlcpy(use.user, logon.user, sizeof(use.user));
    base_strlcpy(use.domain, logon.domain, sizeof(use.domain));
    base_memset(use.password, 0, sizeof(use.password));
    return user_write((void *)SYSCALL_ARG0(frame), &use, sizeof(use));
}

static int64_t sys_server_time(syscall_frame *frame)
{
    char       server[256];
    connection c;
    int64_t    r = user_string(server, (const char *)SYSCALL_ARG0(frame), sizeof(server));

    if(r < 0) return r;

    // "\\\\SERVER" and "SERVER" alike.
    const char *name = server;

    while(*name == '\\' || *name == '/') name++;

    if((r = connect_server(&c, name)) < 0)
    {
        end(&c);
        return r;
    }

    smb_status status = smb_negotiate(c.client, &c.transport);
    uint64_t   time   = c.client->server_time;

    c.client->connected = false;  // Nothing to log off from.
    end(&c);

    // A server that wants signing still tells its time.
    if(status != SMB_STATUS_SUCCESS && status != SMB_STATUS_NOT_SUPPORTED) return error_of(status);

    return user_write((void *)SYSCALL_ARG1(frame), &time, sizeof(time));
}

void redirector_syscalls_init(void)
{
    syscall_register(DOS64_SYS_NET_LOGON, sys_logon);
    syscall_register(DOS64_SYS_NET_LOGOFF, sys_logoff);
    syscall_register(DOS64_SYS_NET_WHO, sys_who);
    syscall_register(DOS64_SYS_NET_SERVER_TIME, sys_server_time);
    syscall_register(DOS64_SYS_NET_USE, sys_use);
    syscall_register(DOS64_SYS_NET_UNUSE, sys_unuse);
    syscall_register(DOS64_SYS_NET_USE_INFO, sys_use_info);
}