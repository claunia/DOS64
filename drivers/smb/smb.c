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
 * @brief SMB.IFS: servers' shares and printers, by SMB1 to SMB 3.1.1, as an installable file system (D131, D147, D392).
 *
 * A remote file system driver (FSA_REMOTE, FSA_UNC, FSA_LOCK), loaded by IFS= or DEVLOAD: the kernel attaches a drive
 * to it with FS_ATTACH for NET USE, a share named by a UNC name without a letter, and a printer as the device
 * \DEV\LPTn, each with NET's dos64_net_use, NET LOGON's logon put in by the kernel when it names no user. The
 * protocol's sources beside it, drivers/fs's adapter from the FS_* calls to lib/fs's volumes, and the parts of lib/fs,
 * lib/nls and lib/base they need, are built into it.
 *
 * Each drive and each share has a connection of its own: a TCP connection to the server's port 445, an SMB2 session as
 * the user given, and the share's tree, made a volume by smbfs, which the adapter serves. FSA_DETACH lets the volume
 * go, and its connection with it. A connection that fails leaves the drive, whose operations then fail as a drive that
 * is not ready. The server checks every client's sharing modes and locks, DOS64's programs' among them.
 *
 * FS_VERIFYUNCNAME's first pass takes a server this driver is connected to, its second one that answers on port 445,
 * whose TCP connection the next attachment to it takes. NET VIEW, NET PASSWORD and NET TIME are FS_FSCTL's redirector
 * functions, each with a session of its own for the call, NET VIEW's and NET PASSWORD's through the server's IPC$.
 *
 * A printer's jobs are files created on its share, written and closed, which the server then prints: the kernel
 * decides when a job begins and ends (D266), and opens the device for each.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/ifs.h>
#include <dos64/syscalls.h>
#include <drvargs/drvargs.h>
#include "fsd.h"
#include "rpc.h"
#include "samr.h"
#include "smbfs.h"

#define CONNECTIONS 32
#define SMB_PORT    445
#define CONNECT_MS  10000
#define TRANSFER_MS 30000  ///< Without progress, a connection is taken for lost.
#define RPC_BUFFER  65536  ///< For an RPC call's request and response.

typedef struct
{
    bool          used;
    bool          printer;  ///< A printer share's, attached as \DEV\LPTn.
    bool          in_job;   ///< A print job is open on the printer share.
    smb_fid       job;
    uint64_t      job_at;  ///< Where the job's next bytes go.
    int64_t       tcp;
    smb_client   *client;
    uint32_t      tree;
    smb_transport transport;
    char          attached[260];  ///< What the kernel attached it by: "X:", "\\server\share" or "\DEV\LPTn".
    char          unc[260];
    char          user[64];
} connection;

static connection connections[CONNECTIONS];

/** The TCP connection FS_VERIFYUNCNAME's second pass opened to a server, which the next attachment to it takes. */
static struct
{
    int64_t tcp;
    char    server[256];
} pending = {-1, ""};

DOS64_FSD_EXPORT char          FS_NAME[] = "SMB";
DOS64_FSD_EXPORT unsigned long FS_ATTRIBUTE =
    FSA_REMOTE | FSA_UNC | FSA_LOCK | FSA_LVL7 | FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);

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
    c->tcp = -1;
}

/** The volume was unmounted: its connection goes. */
static void unmounted(void *context) { end(context); }

static int error_of(smb_status status)
{
    switch(status)
    {
        case SMB_STATUS_LOGON_FAILURE:
        case SMB_STATUS_ACCESS_DENIED:
            return DOS64_E_NETWORK_ACCESS_DENIED;
        case SMB_STATUS_BAD_NETWORK_NAME:
            return DOS64_E_BAD_NETWORK_NAME;
        case SMB_STATUS_NOT_SUPPORTED:
            return DOS64_E_NOT_SUPPORTED;
        default:
            return DOS64_E_BAD_NETWORK_PATH;
    }
}

/** The server of a UNC name, "\\server\..." or "server": false when it has none or it is too long. */
static bool server_of(const char *name, char *server, size_t size)
{
    while(*name == '\\' || *name == '/') name++;

    size_t length = 0;

    while(name[length] && name[length] != '\\' && name[length] != '/') length++;

    if(!length || length >= size) return false;

    base_memcpy(server, name, length);
    server[length] = '\0';
    return true;
}

/** Splits "\\server\share" at the server's end: false unless it is one, with nothing after the share. */
static bool parse_unc(const char *unc, char *server, size_t size, const char **share)
{
    if((unc[0] != '\\' && unc[0] != '/') || (unc[1] != '\\' && unc[1] != '/') || !server_of(unc, server, size))
        return false;

    *share = unc + 2 + base_strlen(server);

    if(!**share) return false;

    (*share)++;

    // The share's name, without a path below it.
    if(!**share) return false;

    for(const char *p = *share; *p; p++)
        if(*p == '\\' || *p == '/') return false;

    return true;
}

/** Opens a TCP connection to the server's port 445 for @p c, or takes the pending one to it: 0, or an error code. */
static int connect_server(connection *c, const char *server)
{
    *c           = (connection){.used = true, .tcp = -1};
    c->transport = (smb_transport){transport_send, transport_receive, transport_random, transport_filetime, c};

    if(pending.tcp >= 0 && !base_strcasecmp(pending.server, server))
    {
        c->tcp      = pending.tcp;
        pending.tcp = -1;
    }
    else if((c->tcp = dos64k_tcp_connect(server, SMB_PORT, CONNECT_MS)) < 0)
    {
        dos64k_log("smb: cannot connect to %s, port %u", server, SMB_PORT);
        c->tcp = -1;
        return DOS64_E_BAD_NETWORK_PATH;
    }

    if((c->client = dos64k_alloc(sizeof(smb_client))) == NULL) return DOS64_E_NO_MEMORY;

    return 0;
}

/** A free connection, or NULL. */
static connection *free_connection(void)
{
    for(int i = 0; i < CONNECTIONS; i++)
        if(!connections[i].used) return &connections[i];

    return NULL;
}

/** The connection attached by @p name, or NULL. */
static connection *attached_by(const char *name)
{
    for(int i = 0; i < CONNECTIONS; i++)
        if(connections[i].used && !base_strcasecmp(connections[i].attached, name)) return &connections[i];

    return NULL;
}

/** Whether @p name is a printer's device, "\DEV\LPTn". */
static bool is_printer_device(const char *name) { return !base_strncasecmp(name, "\\DEV\\LPT", 8) && name[8]; }

/** Copies what the kernel gives with FSA_ATTACH, NET's dos64_net_use, its strings ended. */
static int use_of(const void *pParm, unsigned short length, dos64_net_use *use)
{
    if(!pParm || length < sizeof(*use)) return ERROR_INVALID_PARAMETER;

    base_memcpy(use, pParm, sizeof(*use));

    if(use->size < sizeof(*use)) return ERROR_INVALID_PARAMETER;

    use->unc[sizeof(use->unc) - 1]           = '\0';
    use->user[sizeof(use->user) - 1]         = '\0';
    use->password[sizeof(use->password) - 1] = '\0';
    use->domain[sizeof(use->domain) - 1]     = '\0';
    return 0;
}

/**
 * Connects @p c to the share @p use names, as its user: the session, then the tree, a printer's when @p printer.
 * 0, or an error code; @p c is ended on failure.
 */
static int connect_share(connection *c, dos64_net_use *use, bool printer)
{
    char        server[256], unc[260];
    const char *share;

    if(!parse_unc(use->unc, server, sizeof(server), &share)) return DOS64_E_BAD_NETWORK_PATH;

    int error = connect_server(c, server);

    if(error)
    {
        end(c);
        return error;
    }

    base_strlcpy(c->user, use->user, sizeof(c->user));

    smb_status status =
        smb_connect(c->client, &c->transport, use->user, use->domain, use->password, dos64k_host_name());

    // The tree is named as the user wrote it, with backslashes.
    base_snprintf(unc, sizeof(unc), "\\\\%s\\%s", server, share);

    if(status == SMB_STATUS_SUCCESS)
        status =
            printer ? smb_tree_connect_printer(c->client, unc, &c->tree) : smb_tree_connect(c->client, unc, &c->tree);

    if(status != SMB_STATUS_SUCCESS)
    {
        dos64k_log("smb: %s: refused, status %08x", unc, status);
        end(c);
        return error_of(status);
    }

    base_strlcpy(c->unc, unc, sizeof(c->unc));
    c->printer = printer;
    return 0;
}

/** Attaches a drive or a share: a connection, whose tree becomes the volume of the VPB @p pvpfsd. */
static int attach_volume(char *pDev, struct vpfsd *pvpfsd, dos64_net_use *use)
{
    connection *c = free_connection();

    if(!c) return ERROR_TOO_MANY_OPEN_FILES;

    if(!pvpfsd) return ERROR_INVALID_PARAMETER;

    int error = connect_share(c, use, false);

    if(error) return error;

    const char *share = base_strrchr(c->unc, '\\') + 1;
    smbfs_host  host  = {dos64k_alloc, dos64k_free, milliseconds, dos64k_local_time, dos64k_utc_time, unmounted, c};
    fs_volume  *volume;

    if(smbfs_mount(c->client, c->tree, share, &host, &volume) != FS_OK)
    {
        end(c);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    base_strlcpy(c->attached, pDev, sizeof(c->attached));

    // The adapter has it from now on, and its release unmounts it, which ends the connection.
    if(fsd_adopt(volume, pvpfsd, 0))
    {
        fs_unmount(volume);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    dos64k_log("smb: %s is %s, dialect %04x, %s%s", pDev, c->unc, c->client->dialect,
               c->client->guest ? "as a guest"
               : c->user[0]     ? c->user
                                : "anonymously",
               c->client->encrypting
                   ? c->client->cipher == 2 ? ", encrypted (AES-128-GCM)" : ", encrypted (AES-128-CCM)"
               : c->client->signing ? ", signed"
                                    : "");
    return 0;
}

/** Attaches a printer, \DEV\LPTn: a connection to its printer share, which @p pcdfsd keeps. */
static int attach_printer(char *pDev, struct cdfsd *pcdfsd, dos64_net_use *use)
{
    connection *c = free_connection();

    if(!c) return ERROR_TOO_MANY_OPEN_FILES;

    if(!pcdfsd) return ERROR_INVALID_PARAMETER;

    int error = connect_share(c, use, true);

    if(error) return error;

    base_strlcpy(c->attached, pDev, sizeof(c->attached));
    *(connection **)(void *)pcdfsd->cdd_work = c;
    dos64k_log("smb: %s is %s, dialect %04x", pDev + 5, c->unc, c->client->dialect);
    return 0;
}

/** What FSA_ATTACH_INFO tells: NET's dos64_net_use_info, its drive and printer the kernel's to fill in. */
static int attach_info(const connection *c, void *pParm, unsigned short *pLen)
{
    dos64_net_use_info info;

    if(!pParm || !pLen) return ERROR_INVALID_PARAMETER;

    base_memset(&info, 0, sizeof(info));
    info.size = sizeof(info);
    base_strlcpy(info.unc, c->unc, sizeof(info.unc));
    base_strlcpy(info.user, c->user, sizeof(info.user));

    if(c->client)
    {
        info.guest     = c->client->guest;
        info.connected = c->client->connected;
        info.dialect   = c->client->dialect;
    }

    if(*pLen < sizeof(info)) return ERROR_BUFFER_OVERFLOW;

    base_memcpy(pParm, &info, sizeof(info));
    *pLen = sizeof(info);
    return 0;
}

DOS64_FSD_EXPORT int FS_ATTACH(unsigned short flag, char *pDev, struct vpfsd *pvpfsd, struct cdfsd *pcdfsd, void *pParm,
                               unsigned short *pLen)
{
    if(!pDev) return ERROR_INVALID_PARAMETER;

    bool device = is_printer_device(pDev);

    switch(flag)
    {
        case FSA_ATTACH:
        {
            dos64_net_use use;
            int           error = use_of(pParm, pLen ? *pLen : 0, &use);

            if(!error && attached_by(pDev)) error = DOS64_E_ALREADY_ASSIGNED;

            if(!error) error = device ? attach_printer(pDev, pcdfsd, &use) : attach_volume(pDev, pvpfsd, &use);

            base_memset(&use, 0, sizeof(use));

            if(pParm && pLen && *pLen >= sizeof(use))
                base_memset(((dos64_net_use *)pParm)->password, 0, sizeof(use.password));

            return error;
        }
        case FSA_DETACH:
        {
            // A drive's volume goes, which ends its connection.
            if(!device) return pvpfsd ? fsd_mount(NULL, MOUNT_RELEASE, NULL, pvpfsd, 0, NULL) : ERROR_INVALID_DRIVE;

            connection *c = attached_by(pDev);

            if(!c) return ERROR_INVALID_DRIVE;

            end(c);

            if(pcdfsd) *(connection **)(void *)pcdfsd->cdd_work = NULL;

            return 0;
        }
        case FSA_ATTACH_INFO:
        {
            connection *c = attached_by(pDev);

            return c ? attach_info(c, pParm, pLen) : ERROR_INVALID_DRIVE;
        }
        default:
            return ERROR_INVALID_FUNCTION;
    }
}

DOS64_FSD_EXPORT int FS_VERIFYUNCNAME(unsigned short flag, char *pName)
{
    char server[256];

    if(!pName || pName[0] != '\\' || pName[1] != '\\' || !server_of(pName, server, sizeof(server)))
        return ERROR_INVALID_NAME;

    // What this driver knows: a server it is connected to.
    if(flag == VUN_PASS1)
    {
        for(int i = 0; i < CONNECTIONS; i++)
        {
            char other[256];

            if(connections[i].used && server_of(connections[i].unc, other, sizeof(other)) &&
               !base_strcasecmp(other, server))
                return 0;
        }

        return DOS64_E_BAD_NETWORK_PATH;
    }

    if(flag != VUN_PASS2) return ERROR_INVALID_PARAMETER;

    // The network: a server that answers on SMB's port, whose connection the attachment takes.
    if(pending.tcp >= 0 && !base_strcasecmp(pending.server, server)) return 0;

    int64_t tcp = dos64k_tcp_connect(server, SMB_PORT, CONNECT_MS);

    if(tcp < 0)
    {
        dos64k_log("smb: cannot connect to %s, port %u", server, SMB_PORT);
        return DOS64_E_BAD_NETWORK_PATH;
    }

    if(pending.tcp >= 0) dos64k_tcp_close(pending.tcp);

    pending.tcp = tcp;
    base_strlcpy(pending.server, server, sizeof(pending.server));
    return 0;
}

// FS_FSCTL's redirector functions: NET TIME, NET VIEW and NET PASSWORD.

/** A session with @p server as @p user: 0, or an error code. */
static int session(connection *c, const char *server, const char *user, const char *domain, const char *password)
{
    int error = connect_server(c, server);

    if(error) return error;

    smb_status status = smb_connect(c->client, &c->transport, user, domain, password, dos64k_host_name());

    return status == SMB_STATUS_SUCCESS ? 0 : error_of(status);
}

static int server_time(const char *pParm, unsigned long lenParm, char *pData, unsigned long lenData,
                       unsigned long *plenDataIO)
{
    char       server[256];
    connection c = {.tcp = -1};

    if(!pParm || !lenParm || lenData < sizeof(uint64_t)) return ERROR_INVALID_PARAMETER;

    base_memcpy(server, pParm, lenParm < sizeof(server) ? lenParm : sizeof(server));
    server[sizeof(server) - 1] = '\0';

    char name[256];

    if(!server_of(server, name, sizeof(name))) return DOS64_E_BAD_NETWORK_PATH;

    int error = connect_server(&c, name);

    if(error)
    {
        end(&c);
        return error;
    }

    smb_status status = smb_negotiate(c.client, &c.transport);
    uint64_t   time   = c.client->server_time;

    c.client->connected = false;  // Nothing to log off from.
    end(&c);

    // A server that wants signing still tells its time.
    if(status != SMB_STATUS_SUCCESS && status != SMB_STATUS_NOT_SUPPORTED) return error_of(status);

    base_memcpy(pData, &time, sizeof(time));

    if(plenDataIO) *plenDataIO = sizeof(time);

    return 0;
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

        base_memset(s, 0, sizeof(*s));
        base_strlcpy(s->name, name, sizeof(s->name));
        base_strlcpy(s->remark, remark, sizeof(s->remark));
        s->type = type;
    }

    list->count++;
    return true;
}

/** NET VIEW: the shares that fit in @p pData, and in @p *plenDataIO the bytes all of them take. */
static int view(const char *pParm, unsigned long lenParm, char *pData, unsigned long lenData, unsigned long *plenDataIO)
{
    dos64_net_use use;
    int           error = use_of(pParm, (unsigned short)(lenParm > 0xFFFF ? 0xFFFF : lenParm), &use);

    if(error) return error;

    share_list list = {(dos64_net_share *)(void *)pData, 0, (uint32_t)(lenData / sizeof(dos64_net_share))};
    uint8_t   *rpc  = dos64k_alloc(RPC_BUFFER);
    connection c    = {.tcp = -1};
    char       server[256];

    if(!rpc)
        error = ERROR_NOT_ENOUGH_MEMORY;
    else if(!server_of(use.unc, server, sizeof(server)))
        error = DOS64_E_BAD_NETWORK_PATH;
    else if(!(error = session(&c, server, use.user, use.domain, use.password)))
    {
        smb_status status = smb_share_enum(c.client, server, rpc, RPC_BUFFER, add_share, &list);

        if(status != SMB_STATUS_SUCCESS)
            error = error_of(status);
        else if(plenDataIO)
            *plenDataIO = list.count * (unsigned long)sizeof(dos64_net_share);
    }

    base_memset(&use, 0, sizeof(use));
    end(&c);
    dos64k_free(rpc);
    return error;
}

/** NET PASSWORD: the user's password changed on the server, through its SAMR service. */
static int change_password(const char *pParm, unsigned long lenParm)
{
    dos64_net_password change;

    if(!pParm || lenParm < sizeof(change)) return ERROR_INVALID_PARAMETER;

    base_memcpy(&change, pParm, sizeof(change));

    if(change.size < sizeof(change)) return ERROR_INVALID_PARAMETER;

    change.server[sizeof(change.server) - 1]             = '\0';
    change.user[sizeof(change.user) - 1]                 = '\0';
    change.domain[sizeof(change.domain) - 1]             = '\0';
    change.old_password[sizeof(change.old_password) - 1] = '\0';
    change.new_password[sizeof(change.new_password) - 1] = '\0';

    uint8_t   *rpc = dos64k_alloc(RPC_BUFFER);
    connection c   = {.tcp = -1};
    char       server[256];
    int        error;

    if(!change.user[0])
        error = ERROR_INVALID_PARAMETER;
    else if(!rpc)
        error = ERROR_NOT_ENOUGH_MEMORY;
    else if(!server_of(change.server, server, sizeof(server)))
        error = DOS64_E_BAD_NETWORK_PATH;
    else if(!(error = session(&c, server, change.user, change.domain, change.old_password)))
    {
        smb_status status = smb_change_password(c.client, server, change.user, change.old_password, change.new_password,
                                                rpc, RPC_BUFFER);

        if(status == SMB_STATUS_WRONG_PASSWORD || status == SMB_STATUS_PASSWORD_RESTRICTION)
            status = SMB_STATUS_ACCESS_DENIED;

        error = status == SMB_STATUS_SUCCESS ? 0 : error_of(status);
        dos64k_log("smb: password of %s on %s: %s", change.user, server, error ? "not changed" : "changed");
    }

    base_memset(&change, 0, sizeof(change));

    if(rpc) base_memset(rpc, 0, RPC_BUFFER);

    end(&c);
    dos64k_free(rpc);
    return error;
}

DOS64_FSD_EXPORT int FS_FSCTL(union argdat *pArgDat, unsigned short iArgType, unsigned short func, char *pParm,
                              unsigned long lenParm, unsigned long *plenParmIO, char *pData, unsigned long lenData,
                              unsigned long *plenDataIO)
{
    switch(func)
    {
        case FSCTL_FUNC_NET_SERVER_TIME:
            return server_time(pParm, lenParm, pData, lenData, plenDataIO);
        case FSCTL_FUNC_NET_VIEW:
            return view(pParm, lenParm, pData, lenData, plenDataIO);
        case FSCTL_FUNC_NET_PASSWORD:
            return change_password(pParm, lenParm);
        default:
            return fsd_fsctl(pArgDat, iArgType, func, pParm, lenParm, plenParmIO, pData, lenData, plenDataIO);
    }
}

// Print jobs: the device opened, a file on the printer share, named for the printer, which the server prints as it
// closes.

/** The connection of a printer's job: in its sffsd, after the adapter's pointer, which a job leaves NULL. */
static connection **job_of(struct sffsd *psffsd) { return (connection **)(void *)(psffsd->sfd_work + sizeof(void *)); }

static bool is_job(const struct sffsi *psffsi) { return psffsi->sfi_type == STYPE_DEVICE; }

static int job_begin(struct cdfsd *pcdfsd, char *pName, struct sffsi *psffsi, struct sffsd *psffsd,
                     unsigned short *pusAction)
{
    connection *c = pcdfsd ? *(connection **)(void *)pcdfsd->cdd_work : NULL;

    if(!c || !c->used || !c->printer || !c->client || !c->client->connected) return ERROR_NOT_READY;

    if(c->in_job) return ERROR_SHARING_VIOLATION;

    // "LPT1", the device's name, names the job.
    const char *name   = base_strrchr(pName, '\\') ? base_strrchr(pName, '\\') + 1 : pName;
    smb_status  status = smb_create(c->client, c->tree, name, SMB_ACCESS_WRITE, 0, SMB_FILE_OVERWRITE_IF,
                                    SMB_FILE_NON_DIRECTORY_FILE, &c->job, NULL);

    if(status != SMB_STATUS_SUCCESS)
    {
        dos64k_log("smb: %s: %s cannot print, status %08x", c->attached + 5, c->unc, status);
        return ERROR_NOT_READY;
    }

    c->in_job = true;
    c->job_at = 0;
    base_memset(psffsd, 0, sizeof(*psffsd));
    *job_of(psffsd)       = c;
    psffsi->sfi_type      = STYPE_DEVICE;
    psffsi->sfi_sizel     = 0;
    psffsi->sfi_positionl = 0;

    if(pusAction) *pusAction = FILE_CREATED;

    return 0;
}

static int job_write(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen)
{
    connection *c = *job_of(psffsd);
    size_t      put;

    if(!c || !c->in_job || smb_write(c->client, c->tree, c->job, c->job_at, pData, *pLen, &put) != SMB_STATUS_SUCCESS)
    {
        *pLen = 0;
        return ERROR_NOT_READY;
    }

    c->job_at += put;
    psffsi->sfi_positionl += (long long)put;
    psffsi->sfi_sizel = psffsi->sfi_positionl;
    *pLen             = (unsigned long)put;
    return 0;
}

static int job_end(unsigned short type, struct sffsd *psffsd)
{
    connection *c = *job_of(psffsd);

    if(type != FS_CL_FORSYS || !c || !c->in_job) return 0;

    c->in_job = false;

    if(c->client && c->client->connected) smb_close(c->client, c->tree, c->job);

    dos64k_log("smb: %s: a job of %llu bytes to %s", c->attached + 5, (unsigned long long)c->job_at, c->unc);
    *job_of(psffsd) = NULL;
    return 0;
}

// The entry points: the adapter's, but for the printers' jobs.

DOS64_FSD_EXPORT int FS_OPENCREATE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                   struct sffsi *psffsi, struct sffsd *psffsd, unsigned long ulOpenMode,
                                   unsigned short usOpenFlag, unsigned short *pusAction, unsigned short usAttr,
                                   char *pcEABuf, unsigned short *pfgenflag)
{
    if(pfgenflag) *pfgenflag = 0;

    // A device the kernel attached has no current directory: a printer's job.
    if(!pcdfsi) return job_begin(pcdfsd, pName, psffsi, psffsd, pusAction);

    return fsd_opencreate(pcdfsi, pcdfsd, pName, iCurDirEnd, psffsi, psffsd, ulOpenMode, usOpenFlag, pusAction, usAttr,
                          pcEABuf, pfgenflag);
}

DOS64_FSD_EXPORT int FS_WRITE(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                              unsigned short IOflag)
{ return is_job(psffsi) ? job_write(psffsi, psffsd, pData, pLen) : fsd_write(psffsi, psffsd, pData, pLen, IOflag); }

DOS64_FSD_EXPORT int FS_READ(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                             unsigned short IOflag)
{ return is_job(psffsi) ? ERROR_ACCESS_DENIED : fsd_read(psffsi, psffsd, pData, pLen, IOflag); }

DOS64_FSD_EXPORT int FS_CLOSE(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{ return is_job(psffsi) ? job_end(type, psffsd) : fsd_close(type, IOflag, psffsi, psffsd); }

DOS64_FSD_EXPORT int FS_COMMIT(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{ return is_job(psffsi) ? 0 : fsd_commit(type, IOflag, psffsi, psffsd); }

DOS64_FSD_EXPORT int FS_CHGFILEPTRL(struct sffsi *psffsi, struct sffsd *psffsd, long long offset, unsigned short type,
                                    unsigned short IOflag)
{ return is_job(psffsi) ? ERROR_SEEK : fsd_chgfileptrl(psffsi, psffsd, offset, type, IOflag); }

DOS64_FSD_EXPORT int FS_FILEINFO(unsigned short flag, struct sffsi *psffsi, struct sffsd *psffsd, unsigned short level,
                                 char *pData, unsigned short cbData, unsigned short IOflag)
{ return is_job(psffsi) ? ERROR_NOT_SUPPORTED : fsd_fileinfo(flag, psffsi, psffsd, level, pData, cbData, IOflag); }

DOS64_FSD_EXPORT int FS_NEWSIZEL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned long long len,
                                 unsigned short IOflag)
{ return is_job(psffsi) ? ERROR_NOT_SUPPORTED : fsd_newsizel(psffsi, psffsd, len, IOflag); }

DOS64_FSD_EXPORT int FS_FILELOCKSL(struct sffsi *psffsi, struct sffsd *psffsd, struct filelockl *pUnLockRange,
                                   struct filelockl *pLockRange, unsigned long timeout, unsigned long flags)
{
    if(is_job(psffsi)) return ERROR_NOT_SUPPORTED;

    return fsd_filelocksl(psffsi, psffsd, pUnLockRange, pLockRange, timeout, flags);
}

DOS64_FSD_EXPORT int FS_IOCTL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned short cat, unsigned short func,
                              char *pParm, unsigned long lenMaxParm, unsigned long *plenInOutParm, char *pData,
                              unsigned long lenMaxData, unsigned long *plenInOutData)
{
    if(is_job(psffsi)) return ERROR_NOT_SUPPORTED;

    return fsd_ioctl(psffsi, psffsd, cat, func, pParm, lenMaxParm, plenInOutParm, pData, lenMaxData, plenInOutData);
}

DOS64_FSD_EXPORT int FS_MOUNT(unsigned short flag, struct vpfsi *pvpfsi, struct vpfsd *pvpfsd, unsigned short hVPB,
                              char *pBoot)
{
    (void)flag, (void)pvpfsi, (void)pvpfsd, (void)hVPB, (void)pBoot;

    // A remote FSD's drives are attached, never mounted.
    return ERROR_NOT_SUPPORTED;
}

DOS64_FSD_EXPORT int FS_CHDIR(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pDir,
                              unsigned short iCurDirEnd)
{ return fsd_chdir(flag, pcdfsi, pcdfsd, pDir, iCurDirEnd); }

DOS64_FSD_EXPORT int FS_DELETE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pFile, unsigned short iCurDirEnd)
{ return fsd_delete(pcdfsi, pcdfsd, pFile, iCurDirEnd); }

DOS64_FSD_EXPORT void FS_EXIT(unsigned short uid, unsigned long long pid, unsigned short pdb)
{ fsd_exit(uid, pid, pdb); }

DOS64_FSD_EXPORT int FS_FILEATTRIBUTE(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                      unsigned short iCurDirEnd, unsigned short *pAttr)
{ return fsd_fileattribute(flag, pcdfsi, pcdfsd, pName, iCurDirEnd, pAttr); }

DOS64_FSD_EXPORT int FS_FINDCLOSE(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd) { return fsd_findclose(pfsfsi, pfsfsd); }

DOS64_FSD_EXPORT int FS_FINDFIRST(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                  unsigned short attr, struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData,
                                  unsigned short cbData, unsigned short *pcMatch, unsigned short level,
                                  unsigned short flags)
{ return fsd_findfirst(pcdfsi, pcdfsd, pName, iCurDirEnd, attr, pfsfsi, pfsfsd, pData, cbData, pcMatch, level, flags); }

DOS64_FSD_EXPORT int FS_FINDFROMNAME(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                                     unsigned short *pcMatch, unsigned short level, unsigned long long position,
                                     char *pName, unsigned short flags)
{ return fsd_findfromname(pfsfsi, pfsfsd, pData, cbData, pcMatch, level, position, pName, flags); }

DOS64_FSD_EXPORT int FS_FINDNEXT(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                                 unsigned short *pcMatch, unsigned short level, unsigned short flags)
{ return fsd_findnext(pfsfsi, pfsfsd, pData, cbData, pcMatch, level, flags); }

DOS64_FSD_EXPORT int FS_FLUSHBUF(unsigned short hVPB, unsigned short flag) { return fsd_flushbuf(hVPB, flag); }

DOS64_FSD_EXPORT int FS_FSINFO(unsigned short flag, unsigned short hVPB, char *pData, unsigned short cbData,
                               unsigned short level)
{ return fsd_fsinfo(flag, hVPB, pData, cbData, level); }

/** True when the parameters have /Q. */

DOS64_FSD_EXPORT int FS_INIT(char *szParm, const dos64_driver_info *pInfo, void *pMiniFSD, unsigned short usInstance)
{
    (void)pMiniFSD;

    // ABI 17 left the old redirector's functions out, which an FSD needs none of.
    if(pInfo->abi < 16)
    {
        dos64k_print("SMB.IFS: needs a DOS64 kernel of driver ABI 16 or later; this one is of ABI %u", pInfo->abi);
        return ERROR_NOT_SUPPORTED;
    }

    // Its one switch is /Q; anything else is refused, the driver saying nothing, as the kernel tells the user (D279).
    bool                 quiet      = false;
    const drvargs_switch switches[] = {
        { "Q", &quiet},
        {NULL,   NULL}
    };

    if(!drvargs_switches(szParm, switches)) return ERROR_INVALID_PARAMETER;

    if(!usInstance && !quiet)
        dos64k_print("SMB.IFS: drives and printers of SMB servers, SMB1 to SMB 3.1.1, for NET USE");

    return 0;
}

DOS64_FSD_EXPORT int FS_MKDIR(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                              char *pEABuf, unsigned short flags)
{ return fsd_mkdir(pcdfsi, pcdfsd, pName, iCurDirEnd, pEABuf, flags); }

DOS64_FSD_EXPORT int FS_MOVE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc, unsigned short iSrcCurDirEnd,
                             char *pDst, unsigned short iDstCurDirEnd, unsigned short flags)
{ return fsd_move(pcdfsi, pcdfsd, pSrc, iSrcCurDirEnd, pDst, iDstCurDirEnd, flags); }

DOS64_FSD_EXPORT int FS_PATHINFO(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                 unsigned short iCurDirEnd, unsigned short level, char *pData, unsigned short cbData)
{ return fsd_pathinfo(flag, pcdfsi, pcdfsd, pName, iCurDirEnd, level, pData, cbData); }

DOS64_FSD_EXPORT int FS_PROCESSNAME(char *pNameBuf) { return fsd_processname(pNameBuf); }

DOS64_FSD_EXPORT int FS_RMDIR(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd)
{ return fsd_rmdir(pcdfsi, pcdfsd, pName, iCurDirEnd); }

DOS64_FSD_EXPORT int FS_SHUTDOWN(unsigned short type, unsigned long reserved) { return fsd_shutdown(type, reserved); }

DOS64_FSD_EXPORT int FS_COPY(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc,
                             unsigned short iSrcCurDirEnd, char *pDst, unsigned short iDstCurDirEnd,
                             unsigned short nameType)
{ return fsd_copy(flag, pcdfsi, pcdfsd, pSrc, iSrcCurDirEnd, pDst, iDstCurDirEnd, nameType); }