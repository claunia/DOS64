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
 * @file redirect.c
 * @brief The kernel's side of the network redirectors (D131, D392): NET's system calls on the remote file system
 * drivers, UNC names' shares, network printers, and what the kernel gives drivers: their callers' memory and TCP.
 *
 * NET's system calls (DOS64_SYS_NET_USE to DOS64_SYS_NET_PASSWORD) are the kernel's, made on the installable file
 * systems' calls as OS/2's DosFSAttach and DosFSCtl are: a server's FSD is found by FS_VERIFYUNCNAME, polling the FSDs
 * with FSA_UNC, and remembered; NET USE attaches a drive to it with FS_ATTACH, or a printer as the device \DEV\LPTn,
 * whose print jobs, in printers.c, are FS_OPENCREATE, FS_WRITE and FS_CLOSE on it; NET VIEW, NET PASSWORD and NET TIME
 * are FS_FSCTL's redirector functions. The kernel keeps NET LOGON's logon, and puts it in what NET USE gives an FSD
 * when it names no user. Without an FSD with FSA_UNC, NET's calls fail with DOS64_E_NO_REDIRECTOR, which NET explains.
 *
 * A UNC name in a file call, "\\server\share\DIR", reaches its share through a VPB of its own, which the share is
 * attached to without a letter, as Windows connects a share it is given by name: made as the share is first named, with
 * NET LOGON's logon, and kept for the next names until NET LOGON or NET LOGOFF lets the idle ones go.
 */

#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <fs/fs.h>

#include "core/clock.h"
#include "core/ipstack.h"
#include "core/log.h"
#include "core/printers.h"
#include "core/redirect.h"
#include "core/startup.h"
#include "core/syscall.h"
#include "core/work.h"
#include "dev/random.h"
#include "dev/rtc.h"
#include "dev/timer.h"
#include "fs/drives.h"
#include "fs/ifs.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "proc/syscalls.h"

#define SHARES_MAX  256  ///< The most shares NET VIEW lists.
#define UNC_SHARES  16   ///< Shares attached for UNC names at once.
#define UNC_SERVERS 16   ///< Servers whose FSD is remembered.

/** NET LOGON's logon, for the NET USE calls and UNC names that name no user. */
static struct
{
    char user[64];
    char password[128];
    char domain[64];
} logon;

/** The FSD that took each server named so far. */
static struct
{
    const ifs_fsd *fsd;
    char           server[256];
} servers[UNC_SERVERS];

static unsigned next_server;

/** The shares attached for UNC names: their VPBs, whose attached names say which. */
static unsigned short unc_shares[UNC_SHARES];

/** A network printer, LPTn attached to a remote FSD as the device \DEV\LPTn. */
typedef struct
{
    const ifs_fsd *fsd;  ///< NULL while LPTn is not attached.
    struct cdfsd   cdfsd;
    struct sffsi   fsi;
    struct sffsd   fsd_part;
    bool           open;  ///< A job is open on it.
    char           name[12];
} attached_printer;

static attached_printer printer_devices[PRINTERS];

/** Whether any FSD answers UNC names. */
static bool any_unc_fsd(void)
{
    for(const ifs_fsd *f = ifs_next_fsd(NULL); f; f = ifs_next_fsd(f))
        if(f->attribute & FSA_UNC) return true;

    return false;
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

/**
 * The FSD of the server a UNC name names, "\\server\share" or "\\server": the one that took it before, or the first
 * that FS_VERIFYUNCNAME's passes choose, then remembered. NULL when none does.
 */
static const ifs_fsd *server_fsd(const char *name)
{
    char server[256], unc[FS_PATH_MAX];

    if(!server_of(name, server, sizeof(server))) return NULL;

    for(unsigned i = 0; i < UNC_SERVERS; i++)
        if(servers[i].fsd && !base_strcasecmp(servers[i].server, server)) return servers[i].fsd;

    // The FSD is asked with the name as given, a server's alone with its two backslashes.
    if(name[0] == '\\' && name[1] == '\\')
        base_strlcpy(unc, name, sizeof(unc));
    else
    {
        base_strlcpy(unc, "\\\\", sizeof(unc));
        base_strlcat(unc, server, sizeof(unc));
    }

    const ifs_fsd *fsd = ifs_unc_fsd(unc);

    if(fsd)
    {
        servers[next_server].fsd = fsd;
        base_strlcpy(servers[next_server].server, server, sizeof(servers[next_server].server));
        next_server = (next_server + 1) % UNC_SERVERS;
    }

    return fsd;
}

/** The error a NET call gives when no FSD takes a server: none to ask, or none that knows it. */
static int no_fsd_error(void) { return any_unc_fsd() ? DOS64_E_BAD_NETWORK_PATH : DOS64_E_NO_REDIRECTOR; }

void redirect_fill_logon(dos64_net_use *use)
{
    if(use->user[0] || !logon.user[0]) return;

    base_strlcpy(use->user, logon.user, sizeof(use->user));
    base_strlcpy(use->domain, logon.domain, sizeof(use->domain));

    if(!use->password[0]) base_strlcpy(use->password, logon.password, sizeof(use->password));
}

/** Reads the caller's dos64_net_use, its strings ended. */
static int64_t read_use(const void *user, dos64_net_use *use)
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

// Network printers: LPTn's jobs on the device its FSD attached.

static int64_t job_begin(void *context, const char *name)
{
    attached_printer *p      = context;
    unsigned short    action = 0, generated = 0;

    (void)name;

    if(!p->fsd || !p->fsd->opencreate) return SYSCALL_ERROR(DOS64_E_NOT_READY);

    base_memset(&p->fsi, 0, sizeof(p->fsi));
    base_memset(&p->fsd_part, 0, sizeof(p->fsd_part));
    p->fsi.sfi_mode = DOS64_OPEN_WRITE;
    p->fsi.sfi_PID  = 0;
    p->fsi.sfi_type = STYPE_DEVICE;

    int error =
        p->fsd->opencreate(NULL, &p->cdfsd, p->name, 0xFFFF, &p->fsi, &p->fsd_part, DOS64_OPEN_WRITE,
                           OPEN_ACTION_CREATE_IF_NEW | OPEN_ACTION_REPLACE_IF_EXISTS, &action, 0, NULL, &generated);

    if(error) return SYSCALL_ERROR(DOS64_E_NOT_READY);

    p->open = true;
    return 0;
}

static int64_t job_write(void *context, const void *data, size_t length)
{
    attached_printer *p    = context;
    unsigned long     done = length > 0xFFFFFFFFu ? 0xFFFFFFFFu : (unsigned long)length;

    if(!p->open || !p->fsd->write) return SYSCALL_ERROR(DOS64_E_NOT_READY);

    int error = p->fsd->write(&p->fsi, &p->fsd_part, (char *)data, &done, 0);

    return error ? SYSCALL_ERROR(DOS64_E_NOT_READY) : (int64_t)done;
}

static void job_end(void *context)
{
    attached_printer *p = context;

    if(!p->open) return;

    p->open = false;

    if(p->fsd->close) p->fsd->close(FS_CL_FORSYS, 0, &p->fsi, &p->fsd_part);
}

int64_t redirect_attach_printer(int index, const ifs_fsd *fsd, const char *shown, void *data, unsigned short length)
{
    attached_printer *p = index >= 0 && index < PRINTERS ? &printer_devices[index] : NULL;

    if(!p) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(p->fsd || printers_network(index, NULL, 0)) return SYSCALL_ERROR(DOS64_E_ALREADY_ASSIGNED);

    if(!fsd || !(fsd->attribute & FSA_REMOTE) || !fsd->attach) return SYSCALL_ERROR(DOS64_E_NO_REDIRECTOR);

    base_memset(p, 0, sizeof(*p));
    base_strlcpy(p->name, "\\DEV\\LPT1", sizeof(p->name));
    p->name[8] = (char)('1' + index);

    int error = fsd->attach(FSA_ATTACH, p->name, NULL, &p->cdfsd, data, &length);

    if(error) return SYSCALL_ERROR(error);

    p->fsd = fsd;

    printer_job_ops ops = {job_begin, job_write, job_end, p};
    int64_t         r   = printers_add(index, shown, &ops);

    if(r < 0)
    {
        unsigned short none = 0;

        fsd->attach(FSA_DETACH, p->name, NULL, &p->cdfsd, NULL, &none);
        p->fsd = NULL;
    }

    return r;
}

int64_t redirect_detach_printer(int index)
{
    attached_printer *p = index >= 0 && index < PRINTERS ? &printer_devices[index] : NULL;

    if(!p || !p->fsd) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    // Its job prints first.
    int64_t r = printers_remove(index);

    if(r < 0) return r;

    unsigned short none = 0;

    if(p->fsd->attach) p->fsd->attach(FSA_DETACH, p->name, NULL, &p->cdfsd, NULL, &none);

    p->fsd = NULL;
    return 0;
}

const ifs_fsd *redirect_printer_fsd(int index)
{ return index >= 0 && index < PRINTERS ? printer_devices[index].fsd : NULL; }

/** What the FSD of LPTn says of it: FSA_ATTACH_INFO. */
static int printer_info(int index, dos64_net_use_info *info)
{
    attached_printer *p      = &printer_devices[index];
    unsigned short    length = sizeof(*info);

    return p->fsd->attach(FSA_ATTACH_INFO, p->name, NULL, &p->cdfsd, info, &length);
}

// UNC names' shares.

/** The VPB of a share attached for UNC names, or NULL: one attached by a share's name, without a letter. */
static ifs_vpb *unc_vpb(unsigned short hvpb)
{
    ifs_vpb *v = ifs_vpb_get(hvpb);

    return v && !v->removed && v->attached[0] == '\\' && v->attached[1] == '\\' ? v : NULL;
}

/** The length of a UNC name's "\\server\share", or 0 when it names no share. */
static size_t share_length(const char *canonical)
{
    if(canonical[0] != '\\' || canonical[1] != '\\') return 0;

    const char *server_end = base_strchr(canonical + 2, '\\');

    if(!server_end || server_end == canonical + 2 || !server_end[1]) return 0;

    const char *share_end = base_strchr(server_end + 1, '\\');

    return share_end ? (size_t)(share_end - canonical) : base_strlen(canonical);
}

fs_status redirect_unc_share(const char *canonical, unsigned short *hvpb, unsigned short *root)
{
    size_t length = share_length(canonical);

    if(!length || length >= IFS_ATTACHED) return FS_NOT_DIRECTORY;

    char share[IFS_ATTACHED];

    base_memcpy(share, canonical, length);
    share[length] = '\0';
    *root         = (unsigned short)length;

    int free_slot = -1, idle = -1;

    for(int i = 0; i < UNC_SHARES; i++)
    {
        ifs_vpb *v = unc_vpb(unc_shares[i]);

        if(!v)
        {
            if(free_slot < 0) free_slot = i;

            continue;
        }

        if(!base_strcasecmp(v->attached, share))
        {
            *hvpb = unc_shares[i];
            return FS_OK;
        }

        if(!v->users && idle < 0) idle = i;
    }

    // Room is made by letting go a share nothing uses.
    if(free_slot < 0 && idle >= 0)
    {
        ifs_release(unc_shares[idle]);
        free_slot = idle;
    }

    if(free_slot < 0) return FS_NO_MEMORY;

    const ifs_fsd *fsd = server_fsd(share);

    if(!fsd) return FS_NOT_DIRECTORY;

    dos64_net_use use;

    base_memset(&use, 0, sizeof(use));
    use.size = sizeof(use);
    base_strlcpy(use.unc, share, sizeof(use.unc));
    redirect_fill_logon(&use);

    unsigned short h     = 0;
    int            error = ifs_attach(fsd, share, -1, &use, sizeof(use), &h);

    base_memset(use.password, 0, sizeof(use.password));

    switch(error)
    {
        case 0:
            unc_shares[free_slot] = h;
            *hvpb                 = h;
            return FS_OK;
        case DOS64_E_NETWORK_ACCESS_DENIED:
        case DOS64_E_ACCESS_DENIED:
            return FS_LOCKED;
        case DOS64_E_NO_MEMORY:
            return FS_NO_MEMORY;
        default:
            return FS_NOT_DIRECTORY;
    }
}

/** Lets the UNC names' shares go: those nothing uses at once, the others, with @p force, as their files close. */
static void drop_unc_shares(bool force)
{
    for(int i = 0; i < UNC_SHARES; i++)
    {
        ifs_vpb *v = unc_vpb(unc_shares[i]);

        if(!v)
        {
            unc_shares[i] = 0;
            continue;
        }

        if(!v->users)
            ifs_release(unc_shares[i]);
        else if(force)
            ifs_volume_removed(unc_shares[i]);
        else
            continue;

        unc_shares[i] = 0;
    }
}

// NET's system calls.

/** Whether drive @p index is attached to an FSD that answers UNC names: a network drive NET USE gives. */
static bool unc_drive(int index, unsigned short *hvpb)
{
    const drive   *d = drives_get(index);
    unsigned short h;

    if(!d || d->kind != DRIVE_NETWORK || vfs_volume(index, &h) != FS_OK) return false;

    const ifs_fsd *fsd = ifs_fsd_of(h);

    if(!fsd || !(fsd->attribute & FSA_UNC)) return false;

    if(hvpb) *hvpb = h;

    return true;
}

static int64_t sys_use(syscall_frame *frame)
{
    dos64_net_use use;
    int64_t       r = read_use((const void *)SYSCALL_ARG0(frame), &use);

    if(r < 0) return r;

    // A share's name, "\\server\share", with nothing below it.
    size_t length = share_length(use.unc);

    if(!length || use.unc[length]) return SYSCALL_ERROR(DOS64_E_BAD_NETWORK_PATH);

    if(use.printer && (use.drive || use.printer > PRINTERS)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(use.printer && printers_network(use.printer - 1, NULL, 0)) return SYSCALL_ERROR(DOS64_E_ALREADY_ASSIGNED);

    int index = use.drive ? use.drive - 1 : -1;

    // A letter of no drive DOS could have, as INT 21h AX=5F03h answers it.
    if(!use.printer && index >= DRIVE_COUNT) return SYSCALL_ERROR(DOS64_E_ALREADY_ASSIGNED);

    if(!use.printer && index >= 0 && (drives_get(index) || drives_lost(index)))
        return SYSCALL_ERROR(index < 2 ? DOS64_E_INVALID_DRIVE : DOS64_E_ALREADY_ASSIGNED);

    // NET USE *: the highest free letter, leaving alone a lost one, whose disk may come back (D249). INT 21h AX=5F03h
    // answers 12h, no more files, when there is none.
    if(!use.printer && index < 0)
    {
        for(index = drive_last() - 1; index >= 2 && (drives_get(index) || drives_lost(index)); index--) {}

        if(index < 2) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
    }

    const ifs_fsd *fsd = server_fsd(use.unc);

    if(!fsd) return SYSCALL_ERROR(no_fsd_error());

    redirect_fill_logon(&use);

    if(use.printer)
    {
        r = redirect_attach_printer(use.printer - 1, fsd, use.unc, &use, sizeof(use));
        base_memset(use.password, 0, sizeof(use.password));
        return r < 0 ? r : use.printer;
    }

    int error = vfs_attach_drive(index, fsd, use.unc, &use, sizeof(use));

    base_memset(use.password, 0, sizeof(use.password));
    return error ? SYSCALL_ERROR(error) : index + 1;
}

static int64_t sys_unuse(syscall_frame *frame)
{
    uint64_t drive = SYSCALL_ARG0(frame), force = SYSCALL_ARG1(frame), printer = SYSCALL_ARG2(frame);

    if(!drive && printer) return redirect_detach_printer((int)printer - 1);

    int index = (int)drive - 1;

    if(!unc_drive(index, NULL)) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    fs_status status = vfs_detach_drive(index, force != 0);

    return status == FS_OK ? 0 : SYSCALL_ERROR(DOS64_E_SHARING_VIOLATION);
}

static int64_t sys_use_info(syscall_frame *frame)
{
    uint64_t           wanted = SYSCALL_ARG0(frame), n = 0;
    void              *out = (void *)SYSCALL_ARG1(frame);
    dos64_net_use_info info;
    uint32_t           size;
    int64_t            r = user_read(&size, out, sizeof(size));

    if(r < 0) return r;

    if(size < sizeof(size)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        unsigned short hvpb, length = sizeof(info);

        if(!unc_drive(i, &hvpb) || n++ != wanted) continue;

        base_memset(&info, 0, sizeof(info));
        ifs_attach_info(hvpb, &info, &length);
        info.size    = sizeof(info);
        info.drive   = (uint8_t)(i + 1);
        info.printer = 0;

        return user_write(out, &info, size < sizeof(info) ? size : sizeof(info));
    }

    // The printers come after the drives.
    for(int i = 0; i < PRINTERS; i++)
    {
        if(!printer_devices[i].fsd || n++ != wanted) continue;

        base_memset(&info, 0, sizeof(info));
        printer_info(i, &info);
        info.size    = sizeof(info);
        info.drive   = 0;
        info.printer = (uint8_t)(i + 1);

        return user_write(out, &info, size < sizeof(info) ? size : sizeof(info));
    }

    return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
}

static int64_t sys_logon(syscall_frame *frame)
{
    dos64_net_use use;
    int64_t       r = read_use((const void *)SYSCALL_ARG0(frame), &use);

    if(r < 0) return r;

    if(!any_unc_fsd()) return SYSCALL_ERROR(DOS64_E_NO_REDIRECTOR);

    base_strlcpy(logon.user, use.user, sizeof(logon.user));
    base_strlcpy(logon.password, use.password, sizeof(logon.password));
    base_strlcpy(logon.domain, use.domain, sizeof(logon.domain));
    base_memset(use.password, 0, sizeof(use.password));

    // The shares UNC names reached as the user before are reached anew as this one.
    drop_unc_shares(false);
    return 0;
}

static int64_t sys_logoff(syscall_frame *frame)
{
    bool force = SYSCALL_ARG0(frame) != 0;

    if(!any_unc_fsd()) return SYSCALL_ERROR(DOS64_E_NO_REDIRECTOR);

    // Every drive goes, or none: files open on one keep them all, unless forced.
    if(!force)
        for(int i = 0; i < DRIVE_COUNT; i++)
            if(unc_drive(i, NULL) && vfs_network_busy(i)) return SYSCALL_ERROR(DOS64_E_SHARING_VIOLATION);

    for(int i = 0; i < DRIVE_COUNT; i++)
        if(unc_drive(i, NULL)) vfs_detach_drive(i, true);

    for(int i = 0; i < PRINTERS; i++)
        if(printer_devices[i].fsd) redirect_detach_printer(i);

    drop_unc_shares(true);
    base_memset(&logon, 0, sizeof(logon));
    return 0;
}

static int64_t sys_who(syscall_frame *frame)
{
    dos64_net_use use;
    int64_t       r = read_use((const void *)SYSCALL_ARG0(frame), &use);

    if(r < 0) return r;

    if(!any_unc_fsd()) return SYSCALL_ERROR(DOS64_E_NO_REDIRECTOR);

    base_strlcpy(use.user, logon.user, sizeof(use.user));
    base_strlcpy(use.domain, logon.domain, sizeof(use.domain));
    base_memset(use.password, 0, sizeof(use.password));
    return user_write((void *)SYSCALL_ARG0(frame), &use, sizeof(use));
}

static int64_t sys_server_time(syscall_frame *frame)
{
    char          server[256];
    uint64_t      time = 0;
    int64_t       r    = user_string(server, (const char *)SYSCALL_ARG0(frame), sizeof(server));
    unsigned long n    = 0;

    if(r < 0) return r;

    const ifs_fsd *fsd = server_fsd(server);

    if(!fsd) return SYSCALL_ERROR(no_fsd_error());

    // The server's name alone, "SERVER" of "\\SERVER".
    char name[256];

    if(!server_of(server, name, sizeof(name))) return SYSCALL_ERROR(DOS64_E_BAD_NETWORK_PATH);

    int error = ifs_fsctl_fsd(fsd, FSCTL_FUNC_NET_SERVER_TIME, name, base_strlen(name) + 1, &time, sizeof(time), &n);

    if(error) return SYSCALL_ERROR(error);

    if(n != sizeof(time)) return SYSCALL_ERROR(DOS64_E_BAD_NETWORK_PATH);

    return user_write((void *)SYSCALL_ARG1(frame), &time, sizeof(time));
}

static int64_t sys_view(syscall_frame *frame)
{
    dos64_net_use use;
    int64_t       r = read_use((const void *)SYSCALL_ARG0(frame), &use);

    if(r < 0) return r;

    const ifs_fsd *fsd = server_fsd(use.unc);

    if(!fsd) return SYSCALL_ERROR(no_fsd_error());

    uint64_t         max    = SYSCALL_ARG2(frame) < SHARES_MAX ? SYSCALL_ARG2(frame) : SHARES_MAX;
    size_t           bytes  = sizeof(dos64_net_share) * (max ? max : 1);
    dos64_net_share *shares = kmalloc(bytes);
    unsigned long    needed = 0;

    if(!shares) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    redirect_fill_logon(&use);

    // The FSD writes the shares that fit, and tells how many bytes all of them take.
    int error =
        ifs_fsctl_fsd(fsd, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), shares, max * sizeof(dos64_net_share), &needed);

    base_memset(use.password, 0, sizeof(use.password));

    if(error)
        r = SYSCALL_ERROR(error);
    else
    {
        uint64_t total   = needed / sizeof(dos64_net_share);
        uint64_t written = total < max ? total : max;

        r = written ? user_write((void *)SYSCALL_ARG1(frame), shares, written * sizeof(dos64_net_share)) : 0;

        if(r >= 0) r = (int64_t)total;
    }

    kfree(shares);
    return r;
}

static int64_t sys_password(syscall_frame *frame)
{
    dos64_net_password change;
    int64_t            r = user_read(&change, (const void *)SYSCALL_ARG0(frame), sizeof(uint32_t));

    if(r < 0) return r;

    if(change.size < sizeof(change)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if((r = user_read(&change, (const void *)SYSCALL_ARG0(frame), sizeof(change))) < 0) return r;

    change.server[sizeof(change.server) - 1]             = '\0';
    change.user[sizeof(change.user) - 1]                 = '\0';
    change.domain[sizeof(change.domain) - 1]             = '\0';
    change.old_password[sizeof(change.old_password) - 1] = '\0';
    change.new_password[sizeof(change.new_password) - 1] = '\0';

    const ifs_fsd *fsd = server_fsd(change.server);

    if(!fsd)
    {
        base_memset(&change, 0, sizeof(change));
        return SYSCALL_ERROR(no_fsd_error());
    }

    // The logon's user, whose password the logon then takes.
    bool own = !change.user[0] || !base_strcasecmp(change.user, logon.user);

    if(!change.user[0])
    {
        base_strlcpy(change.user, logon.user, sizeof(change.user));
        base_strlcpy(change.domain, logon.domain, sizeof(change.domain));
    }

    int error = change.user[0] ? ifs_fsctl_fsd(fsd, FSCTL_FUNC_NET_PASSWORD, &change, sizeof(change), NULL, 0, NULL)
                               : DOS64_E_INVALID_PARAMETER;

    if(!error && own && logon.user[0]) base_strlcpy(logon.password, change.new_password, sizeof(logon.password));

    base_memset(&change, 0, sizeof(change));
    return error ? SYSCALL_ERROR(error) : 0;
}

static int64_t net_printer(syscall_frame *frame)
{
    uint64_t printer = SYSCALL_ARG0(frame), op = SYSCALL_ARG1(frame), value = SYSCALL_ARG2(frame);
    uint64_t length = SYSCALL_ARG3(frame);
    int      index  = (int)printer - 1;
    char     setup[DOS64_PRINTER_SETUP_MAX];

    if(op == DOS64_PRINTER_GET_JOBS) return printers_jobs();

    if(op == DOS64_PRINTER_SET_JOBS)
    {
        if(value > DOS64_PRINTER_SEPARATE) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

        printers_set_jobs((unsigned)value);
        return 0;
    }

    if(op == DOS64_PRINTER_FLUSH && printer == 0)
    {
        printers_flush(-1);
        return 0;
    }

    if(printer > PRINTERS || !printers_network(index, NULL, 0)) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    switch(op)
    {
        case DOS64_PRINTER_FLUSH:
            printers_flush(index);
            return 0;
        case DOS64_PRINTER_GET_SETUP:
        {
            size_t  n = printers_setup(index, setup, sizeof(setup));
            int64_t r = n ? user_write((void *)value, setup, n < length ? n : (size_t)length) : 0;

            return r < 0 ? r : (int64_t)n;
        }
        case DOS64_PRINTER_SET_SETUP:
        {
            if(length > sizeof(setup)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

            int64_t r = length ? user_read(setup, (const void *)value, (size_t)length) : 0;

            return r < 0 ? r : printers_set_setup(index, setup, (size_t)length);
        }
        case DOS64_PRINTER_GET_MODE:
            return printers_mode(index);
        case DOS64_PRINTER_SET_MODE:
            return printers_set_mode(index, (unsigned)value);
        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);
    }
}

void redirect_syscalls_init(void)
{
    syscall_register(DOS64_SYS_NET_USE, sys_use);
    syscall_register(DOS64_SYS_NET_UNUSE, sys_unuse);
    syscall_register(DOS64_SYS_NET_USE_INFO, sys_use_info);
    syscall_register(DOS64_SYS_NET_LOGON, sys_logon);
    syscall_register(DOS64_SYS_NET_LOGOFF, sys_logoff);
    syscall_register(DOS64_SYS_NET_WHO, sys_who);
    syscall_register(DOS64_SYS_NET_SERVER_TIME, sys_server_time);
    syscall_register(DOS64_SYS_NET_VIEW, sys_view);
    syscall_register(DOS64_SYS_NET_PASSWORD, sys_password);
    syscall_register(DOS64_SYS_NET_PRINTER, net_printer);
}

// The network redirector's functions of driver ABI 9 and 12, which SMB.SYS used: SMB.IFS, an FSD, takes their place.

DOS64_KERNEL_API int dos64k_redirector_register(const char *name, dos64_redirector handler, void *context)
{
    (void)handler, (void)context;

    klog("net", "%s cannot be a network redirector: file system drivers are", name && *name ? name : "a driver");
    return -DOS64_E_NOT_SUPPORTED;
}

DOS64_KERNEL_API int64_t dos64k_network_drive_add(int index, const char *unc, void *volume)
{
    (void)index, (void)unc, (void)volume;

    return -DOS64_E_NOT_SUPPORTED;
}

DOS64_KERNEL_API int64_t dos64k_network_drive_remove(int index, bool force)
{
    (void)index, (void)force;

    return -DOS64_E_INVALID_DRIVE;
}

DOS64_KERNEL_API bool dos64k_network_drive(int index, char *unc, size_t size, bool *busy)
{
    (void)index, (void)unc, (void)size, (void)busy;

    return false;
}

DOS64_KERNEL_API int64_t dos64k_network_printer_add(int index, const char *unc, const dos64_network_printer *printer,
                                                    void *context)
{
    (void)index, (void)unc, (void)printer, (void)context;

    return -DOS64_E_NOT_SUPPORTED;
}

DOS64_KERNEL_API int64_t dos64k_network_printer_remove(int index)
{
    (void)index;

    return -DOS64_E_INVALID_DRIVE;
}

DOS64_KERNEL_API bool dos64k_network_printer(int index, char *unc, size_t size)
{
    (void)index, (void)unc, (void)size;

    return false;
}

DOS64_KERNEL_API int64_t dos64k_user_read(void *to, const void *user, size_t bytes)
{ return user_read(to, user, bytes); }

DOS64_KERNEL_API int64_t dos64k_user_write(void *user, const void *from, size_t bytes)
{ return user_write(user, from, bytes); }

DOS64_KERNEL_API int64_t dos64k_user_string(char *to, const char *user, size_t size)
{ return user_string(to, user, size); }

static void wait_busy(void)
{
    work_busy_enter();
    kernel_wait();
    work_busy_leave();
}

static net_tcp_conn *tcp_of(int64_t tcp)
{
    net_stack *s = ipstack_stack();

    return tcp >= 0 && tcp < NET_TCP_CONNECTIONS && s->tcp[tcp].used ? &s->tcp[tcp] : NULL;
}

DOS64_KERNEL_API int64_t dos64k_tcp_connect(const char *host, uint16_t port, uint32_t milliseconds)
{
    uint32_t   address, next_hop;
    net_stack *s = ipstack_stack();

    if(ipstack_resolve(host, &address, 1) != 1 || net_route(s, address, &next_hop) < 0)
        return -DOS64_E_BAD_NETWORK_PATH;

    int tcp = net_tcp_connect(s, address, port);

    if(tcp < 0) return -DOS64_E_NO_MEMORY;

    for(uint64_t until = timer_ticks() + milliseconds; tcp_of(tcp) && tcp_of(tcp)->state == TCP_SYN_SENT;)
    {
        if(timer_ticks() >= until) break;

        wait_busy();
    }

    if(!tcp_of(tcp) || tcp_of(tcp)->state != TCP_ESTABLISHED)
    {
        net_tcp_close(s, tcp);
        return -DOS64_E_BAD_NETWORK_PATH;
    }

    return tcp;
}

DOS64_KERNEL_API bool dos64k_tcp_send(int64_t tcp, const void *data, size_t length, uint32_t milliseconds)
{
    const uint8_t *p     = data;
    uint64_t       until = timer_ticks() + milliseconds;

    while(length)
    {
        net_tcp_conn *t = tcp_of(tcp);

        if(!t || t->state == TCP_CLOSED || timer_ticks() >= until) return false;

        int n = net_tcp_send(ipstack_stack(), (int)tcp, p, length);

        if(n < 0) return false;

        if(n == 0)
        {
            wait_busy();
            continue;
        }

        p += n;
        length -= (size_t)n;
        until = timer_ticks() + milliseconds;
    }

    return true;
}

DOS64_KERNEL_API bool dos64k_tcp_receive(int64_t tcp, void *data, size_t length, uint32_t milliseconds)
{
    uint8_t *p     = data;
    uint64_t until = timer_ticks() + milliseconds;

    while(length)
    {
        if(!tcp_of(tcp)) return false;

        int n = net_tcp_receive(ipstack_stack(), (int)tcp, p, length);

        if(n == 0) return false;  // The other end closed the connection.

        if(n < 0)
        {
            net_tcp_conn *t = tcp_of(tcp);

            if(!t || t->state == TCP_CLOSED || timer_ticks() >= until) return false;

            wait_busy();
            continue;
        }

        p += n;
        length -= (size_t)n;
        until = timer_ticks() + milliseconds;
    }

    return true;
}

DOS64_KERNEL_API void dos64k_tcp_close(int64_t tcp)
{
    if(tcp_of(tcp)) net_tcp_close(ipstack_stack(), (int)tcp);
}

DOS64_KERNEL_API const char *dos64k_host_name(void) { return startup_host_name(); }

DOS64_KERNEL_API void dos64k_random(void *buffer, size_t length) { random_bytes(buffer, length); }

DOS64_KERNEL_API bool dos64k_date_time(dos64_date_time *now)
{
    rtc_time t;

    if(!now) return false;

    // The clock's local time, which the RTC holds only with RTC=LOCAL (D255).
    clock_local(&t, NULL);

    // A clock before 1980, which DOS cannot date, was never set: the RTC could not be read, and nobody set the time.
    if(t.year < 1980) return false;

    *now = (dos64_date_time){t.year, t.month, t.day, t.hour, t.minute, t.second};
    return true;
}

DOS64_KERNEL_API int64_t dos64k_local_time(int64_t utc) { return tz_local(clock_zone(), utc); }

DOS64_KERNEL_API int64_t dos64k_utc_time(int64_t local) { return tz_utc_of(clock_zone(), local); }