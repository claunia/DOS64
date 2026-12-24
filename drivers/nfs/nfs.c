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
 * @file nfs.c
 * @brief NFS.IFS: servers' NFS exports as drives, by NFSv3 over TCP, as an installable file system (D392, D397).
 *
 * A remote file system driver (FSA_REMOTE, FSA_UNC, FSA_LOCK), loaded by IFS= or DEVLOAD: the kernel attaches a drive
 * to it with FS_ATTACH for `NET USE X: server:/export`, NET's dos64_net_use naming the export in its unc, its user,
 * password and domain not used, as AUTH_SYS has none. The protocols' sources beside it, drivers/fs's adapter from the
 * FS_* calls to lib/fs's volumes, and the parts of lib/fs, lib/nls and lib/base they need are built into it.
 *
 * An attachment reads NFS.INI, beside the driver, for the export: AUTH_SYS's user, groups and machine name, and the
 * ports, which the server's rpcbind gives where NFS.INI does not. MOUNT's EXPORT lists the server's exports, which
 * `\\server\export` names and NET VIEW use; its MNT gives the export's root and the flavours the server takes. Each
 * drive then has a connection of its own to the server's NFS port, which nfsfs makes a volume of and the adapter
 * serves, connected again when the server dropped it, and one to its lock manager, made at the first lock, which
 * first frees with FREE_ALL what an earlier boot of this machine left locked on that server. FSA_DETACH lets the volume
 * go, and ends with UMNT.
 *
 * FS_VERIFYUNCNAME's first pass takes `\\server\export\below` for a server one of whose exports is attached already,
 * where `/export` is the longest of the exports MOUNT listed that the path is in, and ends the name there, so that the
 * kernel attaches `\\server\export`, whose path may hold several names; the second never does, as an export's name
 * cannot be told from the path below it without asking every server a UNC name names. NET VIEW lists a server's exports
 * as its disk shares; NET TIME and NET PASSWORD are not supported, as NFS has neither.
 *
 * The adapter returns lib/fs's statuses as DOS's errors, which nfsfs chooses so that a refused access is
 * ERROR_ACCESS_DENIED (FS_LOCKED); what lib/fs has no status for, the write fault of a commit, NFS.IFS returns itself
 * from FS_CLOSE and FS_COMMIT, committing before the adapter closes.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/ifs.h>
#include <dos64/syscalls.h>
#include "fsd.h"
#include "mount.h"
#include "nfsfs.h"
#include "nfsini.h"
#include "nlm.h"
#include "rpcbind.h"

#define MOUNTS      32
#define CONNECT_MS  10000
#define TRANSFER_MS 30000  ///< Without progress, a connection is taken for lost.
#define TRANSFER    65536  ///< The most a READ or WRITE moves, as the client's buffers hold.
#define BUFFER      (TRANSFER + 1024)
#define NLM_BUFFER  4096
#define INI_MAX     65536
#define EXPORTS_MAX 8192  ///< Bytes of a server's exports' paths kept, for UNC names.
#define SERVERS     32    ///< Servers whose locks were freed in this boot.

/** A TCP connection, as a transport's context. */
typedef struct
{
    int64_t tcp;
} link;

typedef struct
{
    bool             used;
    char             attached[260];  ///< What the kernel attached it by: "X:" or "\\server\share".
    char             name[260];      ///< "server:/export".
    char             server[256];
    char             export_path[NFSFS_PATH_MAX];
    char             machine[ONCRPC_MACHINE_NAME_MAX + 1];
    nfsini_settings  settings;
    oncrpc_cred      cred;
    uint16_t         nfs_port, mount_port;
    link             nfs_link, nlm_link;
    oncrpc_transport nfs_transport, nlm_transport;
    oncrpc_client    nfs, nlm;
    uint8_t         *buffers;  ///< The NFS client's send and receive buffers, then the NLM client's.
    bool             nlm_tried, nlm_ready;
    char            *exports;  ///< The server's exports, each ended by a NUL, an empty one after the last.
    bool             is_v4;    ///< Spoken to in NFSv4, through @c v4.
    nfs4_client      v4;
    int              lease_timer;  ///< The timer that renews NFSv4's lease, or -1.
} mount;

static mount mounts[MOUNTS];

/** The servers whose locks FREE_ALL freed in this boot. */
static char freed[SERVERS][256];

/** NFS.INI's path, beside the driver's file. */
static char ini_path[260];

/** NFSv4's verifier of this boot, which tells servers that a client of an earlier boot lost its state. */
static uint8_t boot_verifier[NFS4_VERIFIER];

DOS64_FSD_EXPORT char          FS_NAME[] = "NFS";
DOS64_FSD_EXPORT unsigned long FS_ATTRIBUTE =
    FSA_REMOTE | FSA_UNC | FSA_LOCK | FSA_LVL7 | FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);

static bool link_send(void *context, const void *data, size_t length)
{
    link *l = context;

    return l->tcp >= 0 && dos64k_tcp_send(l->tcp, data, length, TRANSFER_MS);
}

static bool link_receive(void *context, void *data, size_t length)
{
    link *l = context;

    return l->tcp >= 0 && dos64k_tcp_receive(l->tcp, data, length, TRANSFER_MS);
}

static void link_close(link *l)
{
    if(l->tcp >= 0) dos64k_tcp_close(l->tcp);

    l->tcp = -1;
}

/** Connects to @p port of @p server, from a reserved port where NFS.INI's Secure= asks: 0, or an error code. */
static int link_open(link *l, const char *server, uint16_t port, bool secure)
{
    int64_t tcp =
        secure ? dos64k_tcp_connect_reserved(server, port, CONNECT_MS) : dos64k_tcp_connect(server, port, CONNECT_MS);

    if(tcp < 0)
    {
        if(tcp == -DOS64_E_ADDRESS_IN_USE)
            dos64k_log("nfs: no reserved port is free to connect to %s, port %u", server, port);
        else
            dos64k_log("nfs: cannot connect to %s, port %u", server, port);

        l->tcp = -1;
        return DOS64_E_BAD_NETWORK_PATH;
    }

    l->tcp = tcp;
    return 0;
}

static uint32_t random_xid(void)
{
    uint32_t xid;

    dos64k_random(&xid, sizeof(xid));
    return xid;
}

/** Days since 1970-01-01 of a date of the Gregorian calendar. */
static int64_t days_of(int64_t year, unsigned month, unsigned day)
{
    year -= month <= 2;

    int64_t  era = (year >= 0 ? year : year - 399) / 400;
    unsigned yoe = (unsigned)(year - era * 400);
    unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;

    return era * 146097 + (int64_t)(yoe * 365 + yoe / 4 - yoe / 100 + doy) - 719468;
}

/** NLM's state number: odd, from the seconds since 1970, so that it grows from boot to boot without being kept. */
static int32_t state_number(void)
{
    dos64_date_time now;

    if(!dos64k_date_time(&now)) return 1;

    int64_t seconds = days_of(now.year, now.month, now.day) * 86400 + now.hour * 3600 + now.minute * 60 + now.second;

    return (int32_t)((uint32_t)seconds | 1);
}

static uint64_t current_process(void)
{
    QSI_PROCID_INFO info = {0};

    FSH_QSYSINFO(QSI_PROCID, &info, sizeof(info));
    return info.PID;
}

static void warn_ini(void *context, unsigned line, const char *why)
{
    (void)context;
    dos64k_log("nfs: NFS.INI, line %u: %s, ignored", line, why);
}

/** NFS.INI's settings for @p export_path of @p server, read now so that a change takes effect at the next NET USE. */
static void read_settings(const char *server, const char *export_path, nfsini_settings *settings)
{
    size_t size  = 0;
    int    error = 0;
    char  *text  = ini_path[0] ? dos64k_read_file(ini_path, INI_MAX, &size, &error) : NULL;

    nfsini_defaults(settings);

    if(!text) return;

    nfsini_read(settings, text, size, server, export_path, warn_ini, NULL);
    dos64k_free(text);
}

/** Splits "server:/export": false when it is not one (a server of one character is a drive's letter). */
static bool parse_export(const char *name, char *server, size_t server_size, char *export_path, size_t export_size)
{
    const char *colon;

    if(name[0] == '[')
    {
        const char *close = base_strchr(name, ']');

        colon = close ? close + 1 : NULL;
    }
    else
        colon = base_strchr(name, ':');

    if(!colon || colon[0] != ':' || colon[1] != '/' || colon - name < 2) return false;

    size_t length = (size_t)(colon - name);

    // An IPv6 address loses its brackets.
    const char *start = name;

    if(name[0] == '[')
    {
        start++;
        length -= 2;
    }

    if(!length || length >= server_size || base_strlen(colon + 1) >= export_size) return false;

    base_memcpy(server, start, length);
    server[length] = '\0';
    base_strlcpy(export_path, colon + 1, export_size);

    // "/export/" is "/export".
    for(size_t end = base_strlen(export_path); end > 1 && export_path[end - 1] == '/'; end--)
        export_path[end - 1] = '\0';

    return true;
}

/** The server of "\\server\..." in @p server: false when it has none. */
static bool unc_server(const char *name, char *server, size_t size)
{
    if((name[0] != '\\' && name[0] != '/') || (name[1] != '\\' && name[1] != '/')) return false;

    name += 2;

    size_t length = 0;

    while(name[length] && name[length] != '\\' && name[length] != '/') length++;

    if(!length || length >= size) return false;

    base_memcpy(server, name, length);
    server[length] = '\0';
    return true;
}

/** "\\server\export\below" as "server" and "/export/below". */
static bool parse_unc(const char *name, char *server, size_t server_size, char *export_path, size_t export_size)
{
    if(!unc_server(name, server, server_size)) return false;

    const char *rest = name + 2 + base_strlen(server);

    if(!*rest || !rest[1] || base_strlen(rest) >= export_size) return false;

    size_t i = 0;

    for(; rest[i]; i++) export_path[i] = rest[i] == '\\' ? '/' : rest[i];

    export_path[i] = '\0';
    return true;
}

/// The connections of a drive.

static bool reconnect(void *context)
{
    mount *m = context;

    // The lease's timer leaves the connection alone while it is made.
    m->v4.busy = true;
    link_close(&m->nfs_link);

    bool failed = link_open(&m->nfs_link, m->server, m->nfs_port, m->settings.secure) != 0;

    m->v4.busy = false;

    if(failed) return false;

    dos64k_log("nfs: %s connected again", m->name);
    return true;
}

static bool server_freed(const char *server)
{
    for(int i = 0; i < SERVERS; i++)
        if(freed[i][0] && !base_strcasecmp(freed[i], server)) return true;

    return false;
}

static void note_freed(const char *server)
{
    for(int i = 0; i < SERVERS; i++)
        if(!freed[i][0])
        {
            base_strlcpy(freed[i], server, sizeof(freed[i]));
            return;
        }
}

/** The port of @p program's @p version, from rpcbind: 0 when it has none or cannot be asked. */
static uint16_t ask_rpcbind(mount *m, uint32_t program, uint32_t version)
{
    link             l         = {-1};
    oncrpc_transport transport = {link_send, link_receive, &l};
    oncrpc_client    client;
    uint16_t         port = 0;

    if(link_open(&l, m->server, m->settings.rpcbind_port, m->settings.secure)) return 0;

    oncrpc_init(&client, &transport, &m->cred, m->buffers, BUFFER, m->buffers + BUFFER, BUFFER, random_xid());

    oncrpc_status status = rpcbind_find_port(&client, program, version, &port);

    link_close(&l);

    if(status != ONCRPC_OK) dos64k_log("nfs: %s's rpcbind: %s", m->server, oncrpc_status_name(status));

    return status == ONCRPC_OK ? port : 0;
}

static oncrpc_client *lock_manager(void *context)
{
    mount *m = context;

    if(m->nlm_ready && m->nlm_link.tcp >= 0) return &m->nlm;

    // A connection the server dropped is made again; a server without a lock manager is not asked twice.
    if(m->nlm_tried && !m->nlm_ready) return NULL;

    m->nlm_tried = true;

    uint16_t port = m->settings.nlm_port ? m->settings.nlm_port : ask_rpcbind(m, NLM_PROGRAM, NLM_VERSION);

    if(!port || link_open(&m->nlm_link, m->server, port, m->settings.secure))
    {
        m->nlm_ready = false;
        return NULL;
    }

    uint8_t *buffers = m->buffers + 2 * BUFFER;

    m->nlm_transport = (oncrpc_transport){link_send, link_receive, &m->nlm_link};
    oncrpc_init(&m->nlm, &m->nlm_transport, &m->cred, buffers, NLM_BUFFER, buffers + NLM_BUFFER, NLM_BUFFER,
                random_xid());

    // What an earlier boot of this machine left locked on the server goes, once a boot, before the first lock.
    if(!server_freed(m->server))
    {
        uint32_t status = nlm_free_all(&m->nlm, m->machine, state_number());

        if(nfs3_is_rpc_error(status))
        {
            dos64k_log("nfs: %s's lock manager: %s", m->server, nlm_status_name(status));
            link_close(&m->nlm_link);
            m->nlm_ready = false;
            return NULL;
        }

        note_freed(m->server);
    }

    m->nlm_ready = true;
    return &m->nlm;
}

static uint64_t process_of(void *context)
{
    (void)context;
    return current_process();
}

static void wait_ms(void *context, uint32_t milliseconds)
{
    (void)context;

    uint64_t until = dos64k_ticks() + milliseconds;

    while(dos64k_ticks() < until) FSH_YIELD();
}

static void log_message(void *context, const char *message)
{
    (void)context;
    dos64k_log("%s", message);
}

/** UMNT of the export, telling the server the drive is gone. */
static void unmount_export(mount *m)
{
    link             l         = {-1};
    oncrpc_transport transport = {link_send, link_receive, &l};
    oncrpc_client    client;

    if(!m->mount_port || !m->buffers || link_open(&l, m->server, m->mount_port, m->settings.secure)) return;

    oncrpc_init(&client, &transport, &m->cred, m->buffers, BUFFER, m->buffers + BUFFER, BUFFER, random_xid());
    mount_umnt(&client, m->export_path);
    link_close(&l);
}

/** Ends a drive's connections, and frees what it kept. */
static void end(mount *m)
{
    if(m->lease_timer >= 0) dos64k_timer_remove(m->lease_timer);

    link_close(&m->nfs_link);
    link_close(&m->nlm_link);

    if(m->buffers) dos64k_free(m->buffers);

    if(m->exports) dos64k_free(m->exports);

    base_memset(m, 0, sizeof(*m));
    m->nfs_link.tcp = -1;
    m->nlm_link.tcp = -1;
    m->lease_timer  = -1;
}

/** The volume was unmounted: the export is unmounted, or NFSv4's client let go, and the connections go. */
static void unmounted(void *context)
{
    mount *m = context;

    if(m->is_v4)
    {
        if(m->lease_timer >= 0) dos64k_timer_remove(m->lease_timer);

        m->lease_timer = -1;
        nfs4_release(&m->v4);
    }
    else
        unmount_export(m);
    dos64k_log("nfs: %s detached", m->name);
    end(m);
}

static mount *free_mount(void)
{
    for(int i = 0; i < MOUNTS; i++)
        if(!mounts[i].used)
        {
            mount *m = &mounts[i];

            base_memset(m, 0, sizeof(*m));
            m->nfs_link.tcp = -1;
            m->nlm_link.tcp = -1;
            m->lease_timer  = -1;
            return m;
        }

    return NULL;
}

static mount *attached_by(const char *name)
{
    for(int i = 0; i < MOUNTS; i++)
        if(mounts[i].used && !base_strcasecmp(mounts[i].attached, name)) return &mounts[i];

    return NULL;
}

/** Copies what the kernel gives with FSA_ATTACH, NET's dos64_net_use, its name ended. */
static int use_of(const void *pParm, unsigned short length, dos64_net_use *use)
{
    if(!pParm || length < sizeof(*use)) return ERROR_INVALID_PARAMETER;

    base_memcpy(use, pParm, sizeof(*use));

    if(use->size < sizeof(*use)) return ERROR_INVALID_PARAMETER;

    use->unc[sizeof(use->unc) - 1] = '\0';
    return 0;
}

typedef struct
{
    char  *out;
    size_t at, size;
} export_list;

static bool keep_export(void *context, const char *path, const char *groups)
{
    export_list *l      = context;
    size_t       length = base_strlen(path) + 1;

    (void)groups;

    // One more NUL ends the list.
    if(l->at + length + 1 > l->size) return false;

    base_memcpy(l->out + l->at, path, length);
    l->at += length;
    l->out[l->at] = '\0';
    return true;
}

/**
 * The length of the longest of the exports @p m's server listed that @p path, "/export/below", is in: the export itself
 * or a path below it. 0 for none.
 */
static size_t longest_export(const mount *m, const char *path)
{
    size_t longest = 0;

    for(const char *e = m->exports; e && *e; e += base_strlen(e) + 1)
    {
        size_t length = base_strlen(e);

        // "/srv/nfs/" is "/srv/nfs"; "/" itself has no name to be a share's.
        while(length > 1 && e[length - 1] == '/') length--;

        if(length > 1 && length > longest && !base_strncmp(e, path, length) && (!path[length] || path[length] == '/'))
            longest = length;
    }

    return longest;
}

/** MOUNT: the server's exports, then MNT of the export, whose root and flavours @p result gets. */
static int mount_and_list(mount *m, mount_result *result)
{
    link             l         = {-1};
    oncrpc_transport transport = {link_send, link_receive, &l};
    oncrpc_client    client;
    int              error = link_open(&l, m->server, m->mount_port, m->settings.secure);

    if(error) return error;

    oncrpc_init(&client, &transport, &m->cred, m->buffers, BUFFER, m->buffers + BUFFER, BUFFER, random_xid());

    // The list of exports, for UNC names; a server that keeps it to itself still mounts.
    if((m->exports = dos64k_alloc(EXPORTS_MAX)) != NULL)
    {
        export_list list = {m->exports, 0, EXPORTS_MAX};

        m->exports[0] = '\0';

        if(mount_export(&client, keep_export, &list) != NFS3_OK && !list.at) m->exports[0] = '\0';
    }

    uint32_t status = mount_mnt(&client, m->export_path, result);

    link_close(&l);

    if(status == NFS3_OK) return 0;

    dos64k_log("nfs: %s: MNT refused, %s", m->name, nfs3_status_name(status));

    switch(status)
    {
        case NFS3ERR_NOENT:
        case NFS3ERR_NOTDIR:
            return DOS64_E_BAD_NETWORK_NAME;
        case NFS3ERR_PERM:
        case NFS3ERR_ACCES:
        case NFS3_E_RPC + ONCRPC_E_AUTH_ERROR:
            return DOS64_E_NETWORK_ACCESS_DENIED;
        default:
            return DOS64_E_BAD_NETWORK_PATH;
    }
}

/** Renews NFSv4's lease, from the kernel's timer, unless a call of the drive's is on the wire. */
static void renew_lease(void *context)
{
    mount *m = context;

    if(!m->used || !m->is_v4 || m->v4.busy || !m->v4.established) return;

    uint32_t status = nfs4_renew(&m->v4);

    // A connection the server dropped is made again, which 4.1's session takes as its own at its next SEQUENCE.
    if(status == NFS3_E_RPC + ONCRPC_E_TRANSPORT && reconnect(m)) status = nfs4_renew(&m->v4);

    if(nfs4_lost_client(status))
    {
        dos64k_log("nfs: %s forgot this client (%s): it is made known again", m->name, nfs4_status_name(status));
        status = nfs4_establish(&m->v4);
    }

    if(status != NFS4_OK) dos64k_log("nfs: %s: the lease was not renewed, %s", m->name, nfs4_status_name(status));
}

/** The DOS64 error of an attachment @p status refused. */
static int refused(uint32_t status)
{
    switch(status)
    {
        case NFS3ERR_NOENT:
        case NFS3ERR_NOTDIR:
            return DOS64_E_BAD_NETWORK_NAME;
        case NFS3ERR_PERM:
        case NFS3ERR_ACCES:
        case NFS4ERR_WRONGSEC:
        case NFS3_E_RPC + ONCRPC_E_AUTH_ERROR:
            return DOS64_E_NETWORK_ACCESS_DENIED;
        default:
            return DOS64_E_BAD_NETWORK_PATH;
    }
}

/**
 * NFSv4, straight on port 2049 or NFS.INI's Port=: the client made known to the server, 4.1 then 4.0 where Version=
 * leaves the choice, and the export's root from the server's. @p absent is set where the server speaks no NFSv4, or
 * neither minor version asked, for Version=Auto to try NFSv3.
 */
static int attach_v4(mount *m, nfs3_fh *root, bool *absent)
{
    uint16_t port  = m->settings.port ? m->settings.port : NFS4_PORT;
    int      error = link_open(&m->nfs_link, m->server, port, m->settings.secure);

    *absent = true;

    if(error) return error;

    m->nfs_port      = port;
    m->nfs_transport = (oncrpc_transport){link_send, link_receive, &m->nfs_link};
    oncrpc_init(&m->nfs, &m->nfs_transport, &m->cred, m->buffers, BUFFER, m->buffers + BUFFER, BUFFER, random_xid());

    uint32_t status = nfs4_null(&m->nfs);

    if(status != NFS4_OK)
    {
        link_close(&m->nfs_link);

        if(status == NFS3_E_RPC + ONCRPC_E_PROG_MISMATCH || status == NFS3_E_RPC + ONCRPC_E_PROG_UNAVAIL)
        {
            dos64k_log("nfs: %s speaks no NFSv4 on port %u", m->server, port);
            return ERROR_NOT_SUPPORTED;
        }

        dos64k_log("nfs: %s: NFSv4's NULL failed, %s", m->name, nfs4_status_name(status));
        return DOS64_E_BAD_NETWORK_PATH;
    }

    // Owners' names: NFS.INI's, a number that is neither the user nor the group standing for any other.
    uint32_t   nobody = NFSINI_DEFAULT_ID - 1;
    char       id[sizeof(m->v4.id)];
    nfs4_names names;

    while(nobody == m->settings.uid || nobody == m->settings.gid) nobody--;

    names =
        (nfs4_names){m->settings.domain, m->settings.user, m->settings.group, m->settings.uid, m->settings.gid, nobody};
    base_snprintf(id, sizeof(id), "DOS64 %s %u", m->machine, (unsigned)(m - mounts));

    uint32_t first = m->settings.version == NFSINI_VERSION_40 ? 0 : 1;
    uint32_t last  = m->settings.version == NFSINI_VERSION_41 ? 1 : 0;

    for(uint32_t minor = first;; minor--)
    {
        nfs4_init(&m->v4, &m->nfs, minor, &names, id, boot_verifier);
        status = nfs4_establish(&m->v4);

        if(status != NFS4ERR_MINOR_VERS_MISMATCH || minor == last) break;
    }

    if(status == NFS4ERR_MINOR_VERS_MISMATCH)
    {
        dos64k_log("nfs: %s takes no NFSv4.%u", m->server, (unsigned)m->v4.minor);
        link_close(&m->nfs_link);
        return ERROR_NOT_SUPPORTED;
    }

    *absent = false;

    nfs3_fattr attr;

    if(status == NFS4_OK) status = nfs4_lookup_path(&m->v4, m->export_path, root, &attr);

    if(status != NFS4_OK)
    {
        dos64k_log("nfs: %s: NFSv4.%u refused, %s", m->name, (unsigned)m->v4.minor, nfs4_status_name(status));

        if(status == NFS4ERR_WRONGSEC) dos64k_log("nfs: %s takes only RPCSEC_GSS (Kerberos)", m->name);

        nfs4_release(&m->v4);
        link_close(&m->nfs_link);
        return refused(status);
    }

    m->is_v4 = true;
    return 0;
}

/** NFSv3: MOUNT's export list and MNT, from rpcbind's ports or NFS.INI's, and the drive's connection to NFS. */
static int attach_v3(mount *m, nfs3_fh *root)
{
    m->mount_port = m->settings.mount_port ? m->settings.mount_port : ask_rpcbind(m, MOUNT_PROGRAM, MOUNT_VERSION);
    m->nfs_port   = m->settings.port ? m->settings.port : ask_rpcbind(m, NFS3_PROGRAM, NFS3_VERSION);

    if(!m->nfs_port) m->nfs_port = NFS3_PORT;

    if(!m->mount_port)
    {
        dos64k_log("nfs: %s: no MOUNT port, from rpcbind or NFS.INI", m->name);
        return DOS64_E_BAD_NETWORK_PATH;
    }

    mount_result result;
    int          error = mount_and_list(m, &result);

    // AUTH_SYS where the server takes it, AUTH_NONE where it takes that alone; Kerberos alone is not spoken.
    if(!error && !mount_takes_flavor(&result, ONCRPC_AUTH_SYS))
    {
        if(mount_takes_flavor(&result, ONCRPC_AUTH_NONE))
            m->cred.flavor = ONCRPC_AUTH_NONE;
        else
        {
            dos64k_log("nfs: %s takes only RPCSEC_GSS (Kerberos), which this client does not speak", m->name);
            m->cred.flavor = ONCRPC_AUTH_SYS;
            unmount_export(m);
            error = DOS64_E_NETWORK_ACCESS_DENIED;
        }
    }

    if(!error) error = link_open(&m->nfs_link, m->server, m->nfs_port, m->settings.secure);

    if(error) return error;

    m->nfs_transport = (oncrpc_transport){link_send, link_receive, &m->nfs_link};
    oncrpc_init(&m->nfs, &m->nfs_transport, &m->cred, m->buffers, BUFFER, m->buffers + BUFFER, BUFFER, random_xid());
    *root = result.root;
    return 0;
}

/** The largest READ and WRITE the server takes, up to what the buffers hold, in @p options. */
static void transfer_sizes(mount *m, const nfs3_fh *root, nfsfs_options *options)
{
    uint64_t most_read = 0, most_write = 0;

    if(m->is_v4)
    {
        nfs4_fs_info info;

        if(nfs4_fs_info_of(&m->v4, root, &info) == NFS4_OK)
        {
            most_read  = info.max_read;
            most_write = info.max_write;

            // The lease is renewed three times in its time.
            uint32_t lease = info.lease_time ? info.lease_time : 90;

            m->lease_timer = dos64k_timer_add(lease * 1000 / 3, renew_lease, m);
        }

        // A session's requests and replies, besides their data.
        if(m->v4.max_response > 1024 && (!most_read || most_read > m->v4.max_response - 1024))
            most_read = m->v4.max_response - 1024;

        if(m->v4.max_request > 1024 && (!most_write || most_write > m->v4.max_request - 1024))
            most_write = m->v4.max_request - 1024;
    }
    else
    {
        nfs3_fsinfo_result info;

        if(nfs3_fsinfo(&m->nfs, root, &info) == NFS3_OK)
        {
            most_read  = info.rtmax;
            most_write = info.wtmax;
        }
    }

    if(most_read && most_read < options->read_size) options->read_size = (uint32_t)most_read;

    if(most_write && most_write < options->write_size) options->write_size = (uint32_t)most_write;
}

/** Attaches a drive, or a share for UNC names: the export mounted, its volume the VPB @p pvpfsd's. */
static int attach_volume(char *pDev, struct vpfsd *pvpfsd, const dos64_net_use *use)
{
    mount *m = free_mount();

    if(!m) return ERROR_TOO_MANY_OPEN_FILES;

    if(!pvpfsd) return ERROR_INVALID_PARAMETER;

    // "server:/export", or "\\server\export" for a server whose exports the driver knows.
    if(!parse_export(use->unc, m->server, sizeof(m->server), m->export_path, sizeof(m->export_path)) &&
       !parse_unc(use->unc, m->server, sizeof(m->server), m->export_path, sizeof(m->export_path)))
        return DOS64_E_BAD_NETWORK_PATH;

    base_snprintf(m->name, sizeof(m->name), base_strchr(m->server, ':') ? "[%s]:%s" : "%s:%s", m->server,
                  m->export_path);
    read_settings(m->server, m->export_path, &m->settings);
    base_strlcpy(m->machine, m->settings.machine[0] ? m->settings.machine : dos64k_host_name(), sizeof(m->machine));

    uint32_t stamp = random_xid();

    if(!oncrpc_cred_sys(&m->cred, stamp, m->machine, m->settings.uid, m->settings.gid, m->settings.groups,
                        m->settings.group_count))
        return ERROR_INVALID_PARAMETER;

    if(!(m->buffers = dos64k_alloc(2 * BUFFER + 2 * NLM_BUFFER))) return ERROR_NOT_ENOUGH_MEMORY;

    m->used = true;  // From here, end() lets it go.

    // NFSv4 where NFS.INI asks for it or leaves the choice; NFSv3 where it asks for it, or the server has no NFSv4.
    nfs3_fh root;
    bool    absent = true;
    int     error  = 0;

    if(m->settings.version != NFSINI_VERSION_3) error = attach_v4(m, &root, &absent);

    if(m->settings.version == NFSINI_VERSION_3 || (m->settings.version == NFSINI_VERSION_AUTO && absent))
        error = attach_v3(m, &root);

    if(error)
    {
        end(m);
        return error;
    }

    // NFSv4 has no MOUNT to list the exports: the export is the one its UNC names take.
    if(m->is_v4 && (m->exports = dos64k_alloc(base_strlen(m->export_path) + 2)) != NULL)
    {
        base_strlcpy(m->exports, m->export_path, base_strlen(m->export_path) + 1);
        m->exports[base_strlen(m->export_path) + 1] = '\0';
    }

    nfsfs_options options;

    base_memset(&options, 0, sizeof(options));
    options.server         = m->server;
    options.export_path    = m->export_path;
    options.machine        = m->machine;
    options.root           = root;
    options.uid            = m->settings.uid;
    options.gid            = m->settings.gid;
    options.group_count    = m->settings.group_count;
    options.hide_dot_files = m->settings.hide_dot_files;
    options.sync           = m->settings.sync;
    options.read_size      = TRANSFER;
    options.write_size     = TRANSFER;
    options.state          = state_number();
    options.v4             = m->is_v4 ? &m->v4 : NULL;
    base_memcpy(options.groups, m->settings.groups, sizeof(uint32_t) * m->settings.group_count);
    transfer_sizes(m, &root, &options);

    nfsfs_host host = {dos64k_alloc, dos64k_free, dos64k_local_time, dos64k_utc_time, reconnect, lock_manager,
                       process_of,   wait_ms,     log_message,       unmounted,       m};
    fs_volume *volume;
    fs_status  status = nfsfs_mount(&m->nfs, &options, &host, &volume);

    if(status != FS_OK)
    {
        dos64k_log("nfs: %s: the export's root cannot be read", m->name);

        if(m->is_v4)
            nfs4_release(&m->v4);
        else
            unmount_export(m);

        end(m);
        return status == FS_LOCKED ? DOS64_E_NETWORK_ACCESS_DENIED : DOS64_E_BAD_NETWORK_NAME;
    }

    base_strlcpy(m->attached, pDev, sizeof(m->attached));

    // The adapter has it from now on, and its release unmounts it, which ends the connections.
    if(fsd_adopt(volume, pvpfsd, 0))
    {
        fs_unmount(volume);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    dos64k_log("nfs: %s is %s, NFSv%s, user %lu, group %lu%s", pDev, m->name,
               !m->is_v4     ? "3"
               : m->v4.minor ? "4.1"
                             : "4.0",
               (unsigned long)m->settings.uid, (unsigned long)m->settings.gid,
               m->cred.flavor == ONCRPC_AUTH_NONE ? ", AUTH_NONE" : "");
    return 0;
}

/** What FSA_ATTACH_INFO tells: NET's dos64_net_use_info, its drive the kernel's to fill in. */
static int attach_info(const mount *m, void *pParm, unsigned short *pLen)
{
    dos64_net_use_info info;

    if(!pParm || !pLen) return ERROR_INVALID_PARAMETER;

    base_memset(&info, 0, sizeof(info));
    info.size = sizeof(info);
    base_strlcpy(info.unc, m->name, sizeof(info.unc));
    info.connected = 1;  // A connection the server dropped is made again at the next call.
    info.dialect   = !m->is_v4 ? 0x0300 : m->v4.minor ? 0x0401 : 0x0400;

    if(*pLen < sizeof(info)) return ERROR_BUFFER_OVERFLOW;

    base_memcpy(pParm, &info, sizeof(info));
    *pLen = sizeof(info);
    return 0;
}

DOS64_FSD_EXPORT int FS_ATTACH(unsigned short flag, char *pDev, struct vpfsd *pvpfsd, struct cdfsd *pcdfsd, void *pParm,
                               unsigned short *pLen)
{
    (void)pcdfsd;

    if(!pDev) return ERROR_INVALID_PARAMETER;

    // An export is a drive, or a share for UNC names; NFS has no printers.
    if(!base_strncasecmp(pDev, "\\DEV\\", 5)) return ERROR_NOT_SUPPORTED;

    switch(flag)
    {
        case FSA_ATTACH:
        {
            dos64_net_use use;
            int           error = use_of(pParm, pLen ? *pLen : 0, &use);

            if(!error && attached_by(pDev)) error = DOS64_E_ALREADY_ASSIGNED;

            if(!error) error = attach_volume(pDev, pvpfsd, &use);

            base_memset(&use, 0, sizeof(use));
            return error;
        }
        case FSA_DETACH:
            // The volume goes, which ends its connections.
            return pvpfsd ? fsd_mount(NULL, MOUNT_RELEASE, NULL, pvpfsd, 0, NULL) : ERROR_INVALID_DRIVE;
        case FSA_ATTACH_INFO:
        {
            mount *m = attached_by(pDev);

            return m ? attach_info(m, pParm, pLen) : ERROR_INVALID_DRIVE;
        }
        default:
            return ERROR_INVALID_FUNCTION;
    }
}

DOS64_FSD_EXPORT int FS_VERIFYUNCNAME(unsigned short flag, char *pName)
{
    char server[256], path[NFSFS_PATH_MAX];

    if(!pName || !unc_server(pName, server, sizeof(server))) return ERROR_INVALID_NAME;

    // The network is never asked: an export's name cannot be told from the path below it without asking MOUNT.
    if(flag != VUN_PASS1) return flag == VUN_PASS2 ? DOS64_E_BAD_NETWORK_PATH : ERROR_INVALID_PARAMETER;

    // "\\server\export\below": a server one of whose exports is attached, "/export" being the longest of those it
    // listed that the path is in.
    if(!parse_unc(pName, server, sizeof(server), path, sizeof(path))) return DOS64_E_BAD_NETWORK_PATH;

    size_t longest = 0;

    for(int i = 0; i < MOUNTS; i++)
        if(mounts[i].used && !base_strcasecmp(mounts[i].server, server))
        {
            size_t length = longest_export(&mounts[i], path);

            if(length > longest) longest = length;
        }

    if(!longest) return DOS64_E_BAD_NETWORK_PATH;

    // The share's name ends where the export's path does, which the kernel attaches; the rest is the path below it.
    pName[2 + base_strlen(server) + longest] = '\0';
    return 0;
}

// FS_FSCTL's redirector functions: NET VIEW lists the exports.

typedef struct
{
    dos64_net_share *shares;
    uint32_t         count, max;
} share_list;

static bool add_share(void *context, const char *path, const char *groups)
{
    share_list *list = context;

    if(list->count < list->max)
    {
        dos64_net_share *s = &list->shares[list->count];

        base_memset(s, 0, sizeof(*s));
        base_strlcpy(s->name, path, sizeof(s->name));
        base_strlcpy(s->remark, groups, sizeof(s->remark));
        s->type = DOS64_SHARE_DISK;
    }

    list->count++;
    return true;
}

/** NET VIEW of the server @p use names, @p m holding what its connections need. */
static int view_server(mount *m, const dos64_net_use *use, char *pData, unsigned long lenData,
                       unsigned long *plenDataIO)
{
    base_memset(m, 0, sizeof(*m));
    m->nfs_link.tcp = m->nlm_link.tcp = -1;

    // "\\server", or "server".
    if(!unc_server(use->unc, m->server, sizeof(m->server)))
        base_strlcpy(m->server, use->unc[0] == '\\' ? use->unc + 2 : use->unc, sizeof(m->server));

    if(!m->server[0] || base_strchr(m->server, '\\')) return DOS64_E_BAD_NETWORK_PATH;

    read_settings(m->server, "", &m->settings);
    base_strlcpy(m->machine, m->settings.machine[0] ? m->settings.machine : dos64k_host_name(), sizeof(m->machine));
    oncrpc_cred_sys(&m->cred, random_xid(), m->machine, m->settings.uid, m->settings.gid, m->settings.groups,
                    m->settings.group_count);

    if(!(m->buffers = dos64k_alloc(2 * BUFFER))) return ERROR_NOT_ENOUGH_MEMORY;

    int error = 0;

    m->mount_port = m->settings.mount_port ? m->settings.mount_port : ask_rpcbind(m, MOUNT_PROGRAM, MOUNT_VERSION);

    link             l         = {-1};
    oncrpc_transport transport = {link_send, link_receive, &l};
    oncrpc_client    client;
    share_list       list = {(dos64_net_share *)(void *)pData, 0, (uint32_t)(lenData / sizeof(dos64_net_share))};

    if(!m->mount_port)
        error = DOS64_E_BAD_NETWORK_PATH;
    else if(!(error = link_open(&l, m->server, m->mount_port, m->settings.secure)))
    {
        oncrpc_init(&client, &transport, &m->cred, m->buffers, BUFFER, m->buffers + BUFFER, BUFFER, random_xid());

        uint32_t status = mount_export(&client, add_share, &list);

        link_close(&l);

        if(status != NFS3_OK)
        {
            dos64k_log("nfs: %s's exports: %s", m->server, nfs3_status_name(status));
            error = DOS64_E_BAD_NETWORK_PATH;
        }
        else if(plenDataIO)
            *plenDataIO = list.count * (unsigned long)sizeof(dos64_net_share);
    }

    dos64k_free(m->buffers);
    return error;
}

/** NET VIEW: the exports that fit in @p pData, and in @p *plenDataIO the bytes all of them take. */
static int view(const char *pParm, unsigned long lenParm, char *pData, unsigned long lenData, unsigned long *plenDataIO)
{
    dos64_net_use use;
    int           error = use_of(pParm, (unsigned short)(lenParm > 0xFFFF ? 0xFFFF : lenParm), &use);

    if(error) return error;

    mount *v = dos64k_alloc(sizeof(mount));

    if(!v) return ERROR_NOT_ENOUGH_MEMORY;

    error = view_server(v, &use, pData, lenData, plenDataIO);
    dos64k_free(v);
    return error;
}

DOS64_FSD_EXPORT int FS_FSCTL(union argdat *pArgDat, unsigned short iArgType, unsigned short func, char *pParm,
                              unsigned long lenParm, unsigned long *plenParmIO, char *pData, unsigned long lenData,
                              unsigned long *plenDataIO)
{
    switch(func)
    {
        case FSCTL_FUNC_NET_VIEW:
            return view(pParm, lenParm, pData, lenData, plenDataIO);
        case FSCTL_FUNC_NET_SERVER_TIME:
        case FSCTL_FUNC_NET_PASSWORD:
            // NFS has neither a server's clock nor a password.
            return ERROR_NOT_SUPPORTED;
        default:
            return fsd_fsctl(pArgDat, iArgType, func, pParm, lenParm, plenParmIO, pData, lenData, plenDataIO);
    }
}

// The entry points: the adapter's, but for what an open, a close and a commit add.

/**
 * @p error, the adapter's, or the DOS error nfsfs could not give it where it is the general failure the adapter made of
 * it: ERROR_NOT_SAME_DEVICE, ERROR_CANNOT_MAKE... Called with the adapter's call, after nfsfs_take_error() forgot an
 * earlier one.
 */
static int passed(int error)
{
    int kept = nfsfs_take_error();

    return error == ERROR_GEN_FAILURE && kept ? kept : error;
}

#define PASSED(call) (nfsfs_take_error(), passed(call))

DOS64_FSD_EXPORT int FS_OPENCREATE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                   struct sffsi *psffsi, struct sffsd *psffsd, unsigned long ulOpenMode,
                                   unsigned short usOpenFlag, unsigned short *pusAction, unsigned short usAttr,
                                   char *pcEABuf, unsigned short *pfgenflag)
{
    if(pfgenflag) *pfgenflag = 0;

    // A device the kernel attached has no current directory: NFS attaches none.
    if(!pcdfsi) return ERROR_NOT_SUPPORTED;

    nfsfs_write_through_next((ulOpenMode & OPEN_FLAGS_WRITE_THROUGH) != 0);

    int error = PASSED(fsd_opencreate(pcdfsi, pcdfsd, pName, iCurDirEnd, psffsi, psffsd, ulOpenMode, usOpenFlag,
                                      pusAction, usAttr, pcEABuf, pfgenflag));

    nfsfs_write_through_next(false);

    // The size and times the open revalidated, which the listing the name was found in may not have yet.
    fs_file *file = error ? NULL : fsd_file_of(psffsd);

    if(file)
    {
        uint64_t size;
        fs_time  c, m, a;

        nfsfs_attributes(file, &size, &c, &m, &a);
        psffsi->sfi_sizel = (long long)size;
        psffsi->sfi_ctime = (dos64_time){c.year, c.month, c.day, c.hour, c.minute, c.second, c.hundredths};
        psffsi->sfi_mtime = (dos64_time){m.year, m.month, m.day, m.hour, m.minute, m.second, m.hundredths};
        psffsi->sfi_atime = (dos64_time){a.year, a.month, a.day, a.hour, a.minute, a.second, a.hundredths};
    }

    return error;
}

DOS64_FSD_EXPORT int FS_CLOSE(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{
    fs_file *file = fsd_file_of(psffsd);

    // A process's locks go with its last handle of the file.
    if(file && type == FS_CL_FORPROC) nfsfs_unlock_process(file, current_process());

    if(!file || type != FS_CL_FORSYS) return fsd_close(type, IOflag, psffsi, psffsd);

    // What was written unstably is committed first, so that a server that lost it fails the close.
    int error  = nfsfs_commit(file);
    int closed = fsd_close(type, IOflag, psffsi, psffsd);

    return error ? error : closed;
}

DOS64_FSD_EXPORT int FS_COMMIT(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{
    (void)type, (void)IOflag, (void)psffsi;

    fs_file *file = fsd_file_of(psffsd);

    return file ? nfsfs_commit(file) : 0;
}

DOS64_FSD_EXPORT int FS_READ(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                             unsigned short IOflag)
{ return PASSED(fsd_read(psffsi, psffsd, pData, pLen, IOflag)); }

DOS64_FSD_EXPORT int FS_WRITE(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                              unsigned short IOflag)
{ return PASSED(fsd_write(psffsi, psffsd, pData, pLen, IOflag)); }

DOS64_FSD_EXPORT int FS_CHGFILEPTRL(struct sffsi *psffsi, struct sffsd *psffsd, long long offset, unsigned short type,
                                    unsigned short IOflag)
{ return fsd_chgfileptrl(psffsi, psffsd, offset, type, IOflag); }

DOS64_FSD_EXPORT int FS_FILEINFO(unsigned short flag, struct sffsi *psffsi, struct sffsd *psffsd, unsigned short level,
                                 char *pData, unsigned short cbData, unsigned short IOflag)
{ return PASSED(fsd_fileinfo(flag, psffsi, psffsd, level, pData, cbData, IOflag)); }

DOS64_FSD_EXPORT int FS_NEWSIZEL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned long long len,
                                 unsigned short IOflag)
{ return PASSED(fsd_newsizel(psffsi, psffsd, len, IOflag)); }

DOS64_FSD_EXPORT int FS_FILELOCKSL(struct sffsi *psffsi, struct sffsd *psffsd, struct filelockl *pUnLockRange,
                                   struct filelockl *pLockRange, unsigned long timeout, unsigned long flags)
{ return PASSED(fsd_filelocksl(psffsi, psffsd, pUnLockRange, pLockRange, timeout, flags)); }

DOS64_FSD_EXPORT int FS_IOCTL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned short cat, unsigned short func,
                              char *pParm, unsigned long lenMaxParm, unsigned long *plenInOutParm, char *pData,
                              unsigned long lenMaxData, unsigned long *plenInOutData)
{ return fsd_ioctl(psffsi, psffsd, cat, func, pParm, lenMaxParm, plenInOutParm, pData, lenMaxData, plenInOutData); }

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
{ return PASSED(fsd_delete(pcdfsi, pcdfsd, pFile, iCurDirEnd)); }

DOS64_FSD_EXPORT void FS_EXIT(unsigned short uid, unsigned long long pid, unsigned short pdb)
{ fsd_exit(uid, pid, pdb); }

DOS64_FSD_EXPORT int FS_FILEATTRIBUTE(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                      unsigned short iCurDirEnd, unsigned short *pAttr)
{ return PASSED(fsd_fileattribute(flag, pcdfsi, pcdfsd, pName, iCurDirEnd, pAttr)); }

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

DOS64_FSD_EXPORT int FS_INIT(char *szParm, const dos64_driver_info *pInfo, void *pMiniFSD, unsigned short usInstance)
{
    (void)pMiniFSD;

    // ABI 18 brought the connections from reserved ports, which NFS.INI's Secure= asks for.
    if(pInfo->abi < 18)
    {
        dos64k_print("NFS.IFS: needs a DOS64 kernel of driver ABI 18 or later; this one is of ABI %u", pInfo->abi);
        return ERROR_NOT_SUPPORTED;
    }

    // Its settings are NFS.INI's: it takes no parameters.
    for(const char *s = szParm ? szParm : ""; *s; s++)
        if(*s != ' ' && *s != '\t')
        {
            dos64k_print("NFS.IFS: takes no parameters; its settings are in NFS.INI");
            return ERROR_INVALID_PARAMETER;
        }

    // NFS.INI is beside the driver.
    if(pInfo->path && base_strlen(pInfo->path) < sizeof(ini_path))
    {
        base_strlcpy(ini_path, pInfo->path, sizeof(ini_path));

        char *name = base_strrchr(ini_path, '\\');

        name = name ? name + 1 : ini_path;
        base_strlcpy(name, "NFS.INI", sizeof(ini_path) - (size_t)(name - ini_path));
    }

    for(int i = 0; i < MOUNTS; i++)
    {
        mounts[i].nfs_link.tcp = mounts[i].nlm_link.tcp = -1;
        mounts[i].lease_timer                           = -1;
    }

    dos64k_random(boot_verifier, sizeof(boot_verifier));

    if(!usInstance)
        dos64k_print("NFS.IFS: drives of NFS servers' exports, NFSv3 and NFSv4, for NET USE X: server:/export");

    return 0;
}

DOS64_FSD_EXPORT int FS_MKDIR(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                              char *pEABuf, unsigned short flags)
{ return PASSED(fsd_mkdir(pcdfsi, pcdfsd, pName, iCurDirEnd, pEABuf, flags)); }

DOS64_FSD_EXPORT int FS_MOVE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc, unsigned short iSrcCurDirEnd,
                             char *pDst, unsigned short iDstCurDirEnd, unsigned short flags)
{ return PASSED(fsd_move(pcdfsi, pcdfsd, pSrc, iSrcCurDirEnd, pDst, iDstCurDirEnd, flags)); }

DOS64_FSD_EXPORT int FS_PATHINFO(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                 unsigned short iCurDirEnd, unsigned short level, char *pData, unsigned short cbData)
{ return PASSED(fsd_pathinfo(flag, pcdfsi, pcdfsd, pName, iCurDirEnd, level, pData, cbData)); }

DOS64_FSD_EXPORT int FS_PROCESSNAME(char *pNameBuf) { return fsd_processname(pNameBuf); }

DOS64_FSD_EXPORT int FS_RMDIR(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd)
{ return PASSED(fsd_rmdir(pcdfsi, pcdfsd, pName, iCurDirEnd)); }

DOS64_FSD_EXPORT int FS_SHUTDOWN(unsigned short type, unsigned long reserved) { return fsd_shutdown(type, reserved); }

DOS64_FSD_EXPORT int FS_COPY(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc,
                             unsigned short iSrcCurDirEnd, char *pDst, unsigned short iDstCurDirEnd,
                             unsigned short nameType)
{ return PASSED(fsd_copy(flag, pcdfsi, pcdfsd, pSrc, iSrcCurDirEnd, pDst, iDstCurDirEnd, nameType)); }