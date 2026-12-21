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
 * @file smb.c
 * @brief SMB.SYS: servers' shares as drive letters, with the SMB client over the kernel's TCP (D131, D147).
 *
 * A loadable driver, the network redirector: the kernel hands it NET's system calls, gives its volumes drive letters
 * and lends it TCP connections (driver ABI 9); without it loaded, NET's calls fail and NET says so. The protocol's
 * sources beside it, and the parts of lib/fs, lib/nls and lib/base it needs, are built into it.
 *
 * Each drive has a connection of its own: a TCP connection to the server's port 445, an SMB2 session as the user
 * given, and the share's tree, made a volume by smbfs. The volume goes when the drive is disconnected, or when the
 * last file open on it closes after a forced disconnection; the connection goes with it. A connection that fails
 * leaves the drive, whose operations then fail as a drive that is not ready.
 *
 * NET VIEW and NET PASSWORD use a session of their own for the call, through the server's IPC$.
 *
 * NET USE LPTn: connects a printer share the same way, a connection of its own, and makes it LPTn's (D266): the
 * kernel decides when a print job begins and ends, and each is a file created on the share, written and closed, which
 * the server then prints.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include "rpc.h"
#include "samr.h"
#include "smbfs.h"

#define SYSCALL_ERROR(code) (-(int64_t)(code))
#define DRIVE_COUNT         26

#define CONNECTIONS 26
#define SMB_PORT    445
#define CONNECT_MS  10000
#define TRANSFER_MS 30000  ///< Without progress, a connection is taken for lost.
#define RPC_BUFFER  65536  ///< For an RPC call's request and response.
#define SHARES_MAX  256
#define PRINTERS    3

typedef struct
{
    bool          used;
    int           drive;    ///< 0 for A:, or -1.
    int           printer;  ///< 0 for LPT1, or -1.
    bool          in_job;   ///< A print job is open on the printer share.
    smb_fid       job;
    uint64_t      job_at;  ///< Where the job's next bytes go.
    int64_t       tcp;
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

static bool transport_send(void *context, const void *data, size_t length)
{ return dos64k_tcp_send(((connection *)context)->tcp, data, length, TRANSFER_MS); }

static bool transport_receive(void *context, void *data, size_t length)
{ return dos64k_tcp_receive(((connection *)context)->tcp, data, length, TRANSFER_MS); }

static void transport_random(void *context, void *buffer, size_t length)
{
    (void)context;
    dos64k_random(buffer, length);
}

static uint64_t transport_filetime(void *context)
{
    (void)context;

    static const smbfs_host zone = {.to_local = dos64k_local_time, .from_local = dos64k_utc_time};
    dos64_date_time         now;
    fs_time                 time = {0};

    if(dos64k_date_time(&now)) time = (fs_time){now.year, now.month, now.day, now.hour, now.minute, now.second, 0};

    return smbfs_filetime(&zone, &time);
}

static uint64_t milliseconds(void) { return dos64k_ticks(); }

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

        dos64k_free(c->client);
    }

    if(c->tcp >= 0) dos64k_tcp_close(c->tcp);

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
    *c           = (connection){.used = true, .drive = -1, .printer = -1, .tcp = -1};
    c->transport = (smb_transport){transport_send, transport_receive, transport_random, transport_filetime, c};

    if((c->tcp = dos64k_tcp_connect(server, SMB_PORT, CONNECT_MS)) < 0)
    {
        dos64k_log("smb: cannot connect to %s, port %u", server, SMB_PORT);
        return c->tcp;
    }

    if((c->client = dos64k_alloc(sizeof(smb_client))) == NULL) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    return 0;
}

/// Print jobs on a printer share: a file named for the program that prints, which the server prints when it closes.

static int64_t job_begin(void *context, const char *name)
{
    connection *c = context;

    if(!c->client || !c->client->connected) return SYSCALL_ERROR(DOS64_E_NOT_READY);

    smb_status status = smb_create(c->client, c->tree, name, SMB_ACCESS_WRITE, 0, SMB_FILE_OVERWRITE_IF,
                                   SMB_FILE_NON_DIRECTORY_FILE, &c->job, NULL);

    if(status != SMB_STATUS_SUCCESS)
    {
        dos64k_log("smb: LPT%d: %s cannot print, status %08x", c->printer + 1, c->unc, status);
        return SYSCALL_ERROR(DOS64_E_NOT_READY);
    }

    c->in_job = true;
    c->job_at = 0;
    return 0;
}

static int64_t job_write(void *context, const void *data, size_t length)
{
    connection *c = context;
    size_t      put;

    if(!c->in_job || smb_write(c->client, c->tree, c->job, c->job_at, data, length, &put) != SMB_STATUS_SUCCESS)
        return SYSCALL_ERROR(DOS64_E_NOT_READY);

    c->job_at += put;
    return (int64_t)put;
}

static void job_end(void *context)
{
    connection *c = context;

    if(!c->in_job) return;

    c->in_job = false;

    if(c->client && c->client->connected) smb_close(c->client, c->tree, c->job);

    dos64k_log("smb: LPT%d: a job of %llu bytes to %s", c->printer + 1, (unsigned long long)c->job_at, c->unc);
}

static const dos64_network_printer printer_jobs = {job_begin, job_write, job_end};

static int64_t sys_use(const uint64_t *args)
{
    dos64_net_use use;
    int64_t       r = dos64k_user_read(&use, (void *)args[0], sizeof(uint32_t));

    if(r < 0) return r;

    if(use.size < sizeof(use)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if((r = dos64k_user_read(&use, (void *)args[0], sizeof(use))) < 0) return r;

    use.unc[sizeof(use.unc) - 1]           = '\0';
    use.user[sizeof(use.user) - 1]         = '\0';
    use.password[sizeof(use.password) - 1] = '\0';
    use.domain[sizeof(use.domain) - 1]     = '\0';

    char        server[256], unc[260];
    const char *share;

    if(!parse_unc(use.unc, server, sizeof(server), &share)) return SYSCALL_ERROR(DOS64_E_BAD_NETWORK_PATH);

    int index = use.drive ? use.drive - 1 : -1;

    if(index >= DRIVE_COUNT) return SYSCALL_ERROR(DOS64_E_ALREADY_ASSIGNED);

    // A printer: LPT1 to LPT3, which must not be a network printer already.
    if(use.printer && (use.drive || use.printer > PRINTERS)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(use.printer && dos64k_network_printer(use.printer - 1, NULL, 0)) return SYSCALL_ERROR(DOS64_E_ALREADY_ASSIGNED);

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

    smb_status status = smb_connect(c->client, &c->transport, use.user, use.domain, use.password, dos64k_host_name());

    base_memset(use.password, 0, sizeof(use.password));

    // The tree is named as the user wrote it, with backslashes.
    base_snprintf(unc, sizeof(unc), "\\\\%s\\%s", server, share);

    if(status == SMB_STATUS_SUCCESS)
        status = use.printer ? smb_tree_connect_printer(c->client, unc, &c->tree)
                             : smb_tree_connect(c->client, unc, &c->tree);

    if(status != SMB_STATUS_SUCCESS)
    {
        dos64k_log("smb: %s: refused, status %08x", unc, status);
        end(c);
        return error_of(status);
    }

    base_strlcpy(c->unc, unc, sizeof(c->unc));

    if(use.printer)
    {
        int64_t added = dos64k_network_printer_add(use.printer - 1, unc, &printer_jobs, c);

        if(added < 0)
        {
            end(c);
            return added;
        }

        c->printer = use.printer - 1;
        dos64k_log("smb: LPT%d is %s, dialect %04x", use.printer, unc, c->client->dialect);
        return use.printer;
    }

    smbfs_host host = {dos64k_alloc, dos64k_free, milliseconds, dos64k_local_time, dos64k_utc_time, unmounted, c};
    fs_volume *volume;

    if(smbfs_mount(c->client, c->tree, share, &host, &volume) != FS_OK)
    {
        end(c);
        return SYSCALL_ERROR(DOS64_E_NO_MEMORY);
    }

    int64_t added = dos64k_network_drive_add(index, unc, volume);

    if(added < 0)
    {
        // The volume's unmounting ends the connection.
        fs_unmount(volume);
        return added;
    }

    index    = (int)added;
    c->drive = index;
    dos64k_log("smb: %c: is %s, dialect %04x, %s%s", 'A' + index, unc, c->client->dialect,
               c->client->guest ? "as a guest"
               : c->user[0]     ? c->user
                                : "anonymously",
               c->client->encrypting
                   ? c->client->cipher == 2 ? ", encrypted (AES-128-GCM)" : ", encrypted (AES-128-CCM)"
               : c->client->signing ? ", signed"
                                    : "");
    return index + 1;
}

static connection *connection_of(int drive)
{
    for(int i = 0; i < CONNECTIONS; i++)
        if(connections[i].used && connections[i].drive == drive) return &connections[i];

    return NULL;
}

static connection *printer_connection(int printer)
{
    for(int i = 0; i < CONNECTIONS; i++)
        if(connections[i].used && connections[i].printer == printer) return &connections[i];

    return NULL;
}

/** Disconnects network printer @p printer, 0 for LPT1: its job prints, and its connection ends. */
static int64_t unuse_printer(int printer)
{
    connection *c = printer_connection(printer);
    int64_t     r = dos64k_network_printer_remove(printer);

    if(r < 0) return r;

    if(c) end(c);

    return 0;
}

static int64_t sys_unuse(const uint64_t *args)
{
    if(!args[0] && args[2]) return unuse_printer((int)args[2] - 1);

    int         index = (int)args[0] - 1;
    connection *c     = connection_of(index);

    // Unmounting the volume, now or when its last file is closed, ends the connection.
    int64_t r = dos64k_network_drive_remove(index, args[1] != 0);

    if(r < 0) return r;

    if(c && c->drive == index) c->drive = -1;

    return 0;
}

static int64_t sys_use_info(const uint64_t *args)
{
    uint64_t wanted = args[0], n = 0;

    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        char unc[260];

        if(!dos64k_network_drive(i, unc, sizeof(unc), NULL) || n++ != wanted) continue;

        connection        *c    = connection_of(i);
        dos64_net_use_info info = {.size = sizeof(info), .drive = (uint8_t)(i + 1)};
        uint32_t           size;
        int64_t            r = dos64k_user_read(&size, (void *)args[1], sizeof(size));

        if(r < 0) return r;

        if(size < sizeof(size)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

        base_strlcpy(info.unc, unc, sizeof(info.unc));

        if(c && c->client)
        {
            base_strlcpy(info.user, c->user, sizeof(info.user));
            info.guest     = c->client->guest;
            info.connected = c->client->connected;
            info.dialect   = c->client->dialect;
        }

        return dos64k_user_write((void *)args[1], &info, size < sizeof(info) ? size : sizeof(info));
    }

    // The printers come after the drives.
    for(int i = 0; i < PRINTERS; i++)
    {
        char unc[260];

        if(!dos64k_network_printer(i, unc, sizeof(unc)) || n++ != wanted) continue;

        connection        *c    = printer_connection(i);
        dos64_net_use_info info = {.size = sizeof(info), .printer = (uint8_t)(i + 1)};
        uint32_t           size;
        int64_t            r = dos64k_user_read(&size, (void *)args[1], sizeof(size));

        if(r < 0) return r;

        if(size < sizeof(size)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

        base_strlcpy(info.unc, unc, sizeof(info.unc));

        if(c && c->client)
        {
            base_strlcpy(info.user, c->user, sizeof(info.user));
            info.guest     = c->client->guest;
            info.connected = c->client->connected;
            info.dialect   = c->client->dialect;
        }

        return dos64k_user_write((void *)args[1], &info, size < sizeof(info) ? size : sizeof(info));
    }

    return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
}

/** Reads the caller's dos64_net_use, its strings ended. */
static int64_t read_use(void *user, dos64_net_use *use)
{
    int64_t r = dos64k_user_read(use, user, sizeof(uint32_t));

    if(r < 0) return r;

    if(use->size < sizeof(*use)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if((r = dos64k_user_read(use, user, sizeof(*use))) < 0) return r;

    use->unc[sizeof(use->unc) - 1]           = '\0';
    use->user[sizeof(use->user) - 1]         = '\0';
    use->password[sizeof(use->password) - 1] = '\0';
    use->domain[sizeof(use->domain) - 1]     = '\0';
    return 0;
}

static int64_t sys_logon(const uint64_t *args)
{
    dos64_net_use use;
    int64_t       r = read_use((void *)args[0], &use);

    if(r < 0) return r;

    base_strlcpy(logon.user, use.user, sizeof(logon.user));
    base_strlcpy(logon.password, use.password, sizeof(logon.password));
    base_strlcpy(logon.domain, use.domain, sizeof(logon.domain));
    base_memset(use.password, 0, sizeof(use.password));
    return 0;
}

static int64_t sys_logoff(const uint64_t *args)
{
    // Every drive goes, or none: files open on one keep them all, unless forced.
    bool busy;

    if(!args[0])
        for(int i = 0; i < DRIVE_COUNT; i++)
            if(dos64k_network_drive(i, NULL, 0, &busy) && busy) return SYSCALL_ERROR(DOS64_E_SHARING_VIOLATION);

    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        if(!dos64k_network_drive(i, NULL, 0, NULL)) continue;

        connection *c = connection_of(i);

        dos64k_network_drive_remove(i, true);

        if(c && c->drive == i) c->drive = -1;
    }

    for(int i = 0; i < PRINTERS; i++)
        if(dos64k_network_printer(i, NULL, 0)) unuse_printer(i);

    base_memset(&logon, 0, sizeof(logon));
    return 0;
}

static int64_t sys_who(const uint64_t *args)
{
    dos64_net_use use;
    int64_t       r = read_use((void *)args[0], &use);

    if(r < 0) return r;

    base_strlcpy(use.user, logon.user, sizeof(use.user));
    base_strlcpy(use.domain, logon.domain, sizeof(use.domain));
    base_memset(use.password, 0, sizeof(use.password));
    return dos64k_user_write((void *)args[0], &use, sizeof(use));
}

static int64_t sys_server_time(const uint64_t *args)
{
    char       server[256];
    connection c;
    int64_t    r = dos64k_user_string(server, (const char *)args[0], sizeof(server));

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

    return dos64k_user_write((void *)args[1], &time, sizeof(time));
}

/** A session with @p server as @p user, or NET LOGON's user when it is empty: 0, or a negated DOS64_E_* code. */
static int64_t session(connection *c, const char *server, const char *user, const char *domain, const char *password)
{
    // "\\\\SERVER" and "SERVER" alike.
    while(*server == '\\' || *server == '/') server++;

    int64_t r = connect_server(c, server);

    if(r < 0) return r;

    if(!user[0] && logon.user[0])
    {
        user     = logon.user;
        domain   = logon.domain;
        password = password[0] ? password : logon.password;
    }

    smb_status status = smb_connect(c->client, &c->transport, user, domain, password, dos64k_host_name());

    return status == SMB_STATUS_SUCCESS ? 0 : error_of(status);
}

typedef struct
{
    dos64_net_share *shares;
    uint32_t         count, max;
} share_list;

static bool add_share(void *context, const char *name, uint32_t type, const char *remark)
{
    share_list *list = context;

    if(list->count < list->max)
    {
        dos64_net_share *s = &list->shares[list->count];

        base_strlcpy(s->name, name, sizeof(s->name));
        base_strlcpy(s->remark, remark, sizeof(s->remark));
        s->type = type;
    }

    list->count++;
    return true;
}

static int64_t sys_view(const uint64_t *args)
{
    dos64_net_use use;
    int64_t       r = read_use((void *)args[0], &use);

    if(r < 0) return r;

    uint64_t   max  = args[2] < SHARES_MAX ? args[2] : SHARES_MAX;
    share_list list = {dos64k_alloc(sizeof(dos64_net_share) * (max ? max : 1)), 0, (uint32_t)max};
    uint8_t   *rpc  = dos64k_alloc(RPC_BUFFER);
    connection c    = {.tcp = -1};

    if(!list.shares || !rpc)
        r = SYSCALL_ERROR(DOS64_E_NO_MEMORY);
    else if((r = session(&c, use.unc, use.user, use.domain, use.password)) == 0)
    {
        const char *server = use.unc;

        while(*server == '\\' || *server == '/') server++;

        smb_status status = smb_share_enum(c.client, server, rpc, RPC_BUFFER, add_share, &list);

        if(status != SMB_STATUS_SUCCESS)
            r = error_of(status);
        else
        {
            size_t written = list.count < max ? list.count : max;

            r = written ? dos64k_user_write((void *)args[1], list.shares, written * sizeof(dos64_net_share)) : 0;

            if(r == 0) r = list.count;
        }
    }

    base_memset(use.password, 0, sizeof(use.password));
    end(&c);
    dos64k_free(rpc);
    dos64k_free(list.shares);
    return r;
}

static int64_t sys_password(const uint64_t *args)
{
    dos64_net_password change;
    int64_t            r = dos64k_user_read(&change, (void *)args[0], sizeof(uint32_t));

    if(r < 0) return r;

    if(change.size < sizeof(change)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if((r = dos64k_user_read(&change, (void *)args[0], sizeof(change))) < 0) return r;

    change.server[sizeof(change.server) - 1]             = '\0';
    change.user[sizeof(change.user) - 1]                 = '\0';
    change.domain[sizeof(change.domain) - 1]             = '\0';
    change.old_password[sizeof(change.old_password) - 1] = '\0';
    change.new_password[sizeof(change.new_password) - 1] = '\0';

    // The logon's user, whose password the logon then takes.
    bool own = !change.user[0] || !base_strcasecmp(change.user, logon.user);

    if(!change.user[0])
    {
        base_strlcpy(change.user, logon.user, sizeof(change.user));
        base_strlcpy(change.domain, logon.domain, sizeof(change.domain));
    }

    uint8_t   *rpc = dos64k_alloc(RPC_BUFFER);
    connection c   = {.tcp = -1};

    if(!change.user[0])
        r = SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
    else if(!rpc)
        r = SYSCALL_ERROR(DOS64_E_NO_MEMORY);
    else if((r = session(&c, change.server, change.user, change.domain, change.old_password)) == 0)
    {
        const char *server = change.server;

        while(*server == '\\' || *server == '/') server++;

        smb_status status = smb_change_password(c.client, server, change.user, change.old_password, change.new_password,
                                                rpc, RPC_BUFFER);

        if(status == SMB_STATUS_WRONG_PASSWORD || status == SMB_STATUS_PASSWORD_RESTRICTION)
            status = SMB_STATUS_ACCESS_DENIED;

        r = status == SMB_STATUS_SUCCESS ? 0 : error_of(status);

        if(r == 0 && own && logon.user[0]) base_strlcpy(logon.password, change.new_password, sizeof(logon.password));

        dos64k_log("smb: password of %s on %s: %s", change.user, server, r == 0 ? "changed" : "not changed");
    }

    base_memset(&change, 0, sizeof(change));

    if(rpc) base_memset(rpc, 0, RPC_BUFFER);

    end(&c);
    dos64k_free(rpc);
    return r;
}

/** NET's system calls, which the kernel hands the redirector. */
static int64_t redirect(void *context, uint32_t number, const uint64_t args[6])
{
    (void)context;

    switch(number)
    {
        case DOS64_SYS_NET_USE:
            return sys_use(args);
        case DOS64_SYS_NET_UNUSE:
            return sys_unuse(args);
        case DOS64_SYS_NET_USE_INFO:
            return sys_use_info(args);
        case DOS64_SYS_NET_LOGON:
            return sys_logon(args);
        case DOS64_SYS_NET_LOGOFF:
            return sys_logoff(args);
        case DOS64_SYS_NET_WHO:
            return sys_who(args);
        case DOS64_SYS_NET_SERVER_TIME:
            return sys_server_time(args);
        case DOS64_SYS_NET_VIEW:
            return sys_view(args);
        case DOS64_SYS_NET_PASSWORD:
            return sys_password(args);
        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);
    }
}

/** True when the command line has /Q. */
static bool quiet(const char *arguments)
{
    for(const char *s = arguments ? arguments : ""; *s; s++)
        if((*s == '/' || *s == '-') && (s[1] | 0x20) == 'q' && (s[2] == 0 || s[2] == ' ' || s[2] == '/')) return true;

    return false;
}

/** Becomes the network redirector, and stays loaded. */
int DriverEntry(const dos64_driver_info *info)
{
    // ABI 12 brought network printers, after the redirector (ABI 9) and local time (ABI 11).
    if(info->abi < 12)
    {
        dos64k_print("SMB.SYS: needs a DOS64 kernel of driver ABI 12 or later; this one is of ABI %u", info->abi);
        return -DOS64_E_NOT_SUPPORTED;
    }

    int r = dos64k_redirector_register("SMB", redirect, NULL);

    if(r < 0)
    {
        dos64k_print("SMB.SYS: another network redirector is loaded");
        return r;
    }

    if(!quiet(info->arguments)) dos64k_print("SMB.SYS: network drives on SMB servers, SMB1 to SMB 3.1.1, for NET USE");

    return 0;
}