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
 * @file vmhgfs.c
 * @brief VMHGFS.IFS: the folders VMware shares with its guest as drives, by HGFS over the backdoor's guest RPC, as an
 * installable file system (D392, D399).
 *
 * A remote file system driver (FSA_REMOTE), loaded by IFS= or DEVLOAD only inside a VMware virtual machine (CPUID's
 * hypervisor leaf says "VMwareVMware" and the backdoor answers GETVERSION). The kernel attaches a drive to it with
 * FS_ATTACH for `NET USE X: .host:/share`, the name VMware's own guests mount its shared folders by, or its URL form
 * `vmware://share`, a directory below the share allowed after either, and `.host:/` for the host's root, whose
 * directories are the shares. NET's dos64_net_use names the folder in its unc; its user and password are not used, as
 * the host shares its folders with its guest alone.
 *
 * Every drive goes through one RPCI channel of the backdoor, opened at the first attachment and closed with the last
 * drive, and one HGFS session on it (version 4's, version 3's header where the host has no sessions); each request
 * is a guest RPC, "f " and the packet. A call that finds the channel or the session lost, as after the virtual machine
 * was suspended, has them opened again and is made once more; open files are lost with the session. hgfsfs makes a
 * volume of each drive's folder, which drivers/fs's adapter serves. HGFS's version 3 has no byte-range locks: the
 * kernel checks DOS64's own (no FSA_LOCK).
 *
 * UNC names, `\\server\share`, are SMB's alone, as the user decided: VMHGFS.IFS has no FSA_UNC. NET VIEW `.host:`
 * (or `vmware://`) lists the shared folders; NET TIME and NET PASSWORD are not supported.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/ifs.h>
#include <dos64/syscalls.h>
#include "fsd.h"
#include "guestrpc.h"
#include "hgfs.h"
#include "hgfsfs.h"

#define MOUNTS 32
#define BUFFER (HGFS_HEADROOM + 65536)  ///< The packets, a READ's or WRITE's of 60 KiB the largest.
#define HOST   ".host:"                 ///< What a name of a shared folder starts with, as VMware's guests name them.
#define URL    "vmware://"              ///< VMware's URL form of the same names.

typedef struct
{
    bool used;
    char attached[260];  ///< What the kernel attached it by: "X:".
    char name[260];      ///< ".host:/share", as NET USE named it.
} mount;

static mount mounts[MOUNTS];
static int   attached_count;

/** The backdoor's channel, the client on it, and its buffer. */
static guestrpc_channel channel;
static hgfs_client      client;
static uint8_t         *buffer;
static bool             connected;

DOS64_FSD_EXPORT char          FS_NAME[]    = "VMHGFS";
DOS64_FSD_EXPORT unsigned long FS_ATTRIBUTE = FSA_REMOTE | FSA_LVL7 | FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);

// The backdoor's instructions, on the port itself. The host's tests give their own.

#ifndef VMHGFS_TEST_PORT

static void port_in(void *context, guestrpc_regs *r)
{
    (void)context;

    uint64_t ax = r->ax, bx = r->bx, cx = r->cx, dx = r->dx, si = r->si, di = r->di;

    __asm__ volatile("inl %%dx, %%eax" : "+a"(ax), "+b"(bx), "+c"(cx), "+d"(dx), "+S"(si), "+D"(di) : : "memory");
    r->ax = ax, r->bx = bx, r->cx = cx, r->dx = dx, r->si = si, r->di = di;
}

static void port_hb_out(void *context, guestrpc_regs *r)
{
    (void)context;

    uint64_t ax = r->ax, bx = r->bx, cx = r->cx, dx = r->dx, si = r->si, di = r->di, bp = r->bp;

    // RBP carries a cookie: it is swapped in for the instruction and back, as nothing else may use it meanwhile.
    __asm__ volatile("xchgq %[bp], %%rbp\n\t"
                     "cld\n\t"
                     "rep outsb\n\t"
                     "xchgq %[bp], %%rbp"
                     : "+a"(ax), "+b"(bx), "+c"(cx), "+d"(dx), "+S"(si), "+D"(di), [bp] "+r"(bp)
                     :
                     : "memory");
    r->ax = ax, r->bx = bx, r->cx = cx, r->dx = dx, r->si = si, r->di = di;
}

static void port_hb_in(void *context, guestrpc_regs *r)
{
    (void)context;

    uint64_t ax = r->ax, bx = r->bx, cx = r->cx, dx = r->dx, si = r->si, di = r->di, bp = r->bp;

    __asm__ volatile("xchgq %[bp], %%rbp\n\t"
                     "cld\n\t"
                     "rep insb\n\t"
                     "xchgq %[bp], %%rbp"
                     : "+a"(ax), "+b"(bx), "+c"(cx), "+d"(dx), "+S"(si), "+D"(di), [bp] "+r"(bp)
                     :
                     : "memory");
    r->ax = ax, r->bx = bx, r->cx = cx, r->dx = dx, r->si = si, r->di = di;
}

static const guestrpc_port backdoor = {port_in, port_hb_out, port_hb_in, NULL};

/** Whether this is a VMware virtual machine: CPUID's hypervisor bit, and its leaf 40000000h's "VMwareVMware". */
static bool in_vmware(void)
{
    uint32_t a = 1, b = 0, c = 0, d = 0;

    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));

    if(!(c & 0x80000000u)) return false;

    a = 0x40000000u, c = 0;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));

    char vendor[13];

    base_memcpy(vendor, &b, 4);
    base_memcpy(vendor + 4, &c, 4);
    base_memcpy(vendor + 8, &d, 4);
    vendor[12] = '\0';
    return !base_strcmp(vendor, "VMwareVMware");
}

#else

extern const guestrpc_port vmhgfs_test_port;
#define backdoor  vmhgfs_test_port
bool                       vmhgfs_test_in_vmware(void);
#define in_vmware vmhgfs_test_in_vmware

#endif

/** The transport: "f " and the packet, as a guest RPC, answered by "1 " and the reply. */
static bool rpc_call(void *context, uint8_t *packet, size_t length, size_t size, size_t *reply_length)
{
    (void)context;

    uint8_t *rpc = packet - 2;
    size_t   got = 0;

    rpc[0] = 'f', rpc[1] = ' ';
    *reply_length = 0;

    if(!guestrpc_send(&channel, rpc, length + 2) || !guestrpc_receive(&channel, rpc, size + 2, &got)) return false;

    // "0 " and why: the host does not share folders with this machine, or the channel is not one it knows.
    if(got < 2 || rpc[0] != '1' || rpc[1] != ' ') return false;

    *reply_length = got - 2;
    return true;
}

static const hgfs_transport transport = {rpc_call, NULL};

/** Ends the session and closes the channel. */
static void disconnect(void)
{
    if(connected) hgfs_destroy_session(&client);

    guestrpc_close(&channel);
    connected = false;
}

/** Opens the channel and the session: 0, or a DOS error. */
static int connect(void)
{
    if(connected) return 0;

    if(!buffer && !(buffer = dos64k_alloc(BUFFER))) return ERROR_NOT_ENOUGH_MEMORY;

    if(!guestrpc_open(&backdoor, GUESTRPC_RPCI, &channel))
    {
        dos64k_log("vmhgfs: the backdoor gives no guest RPC channel");
        return DOS64_E_BAD_NETWORK_PATH;
    }

    hgfs_init(&client, &transport, buffer, BUFFER);

    uint32_t status = hgfs_create_session(&client);

    // A host refusing "f " has its shared folders off: the session's request finds it out.
    if(status == HGFS_STATUS_LOST)
    {
        dos64k_log("vmhgfs: the host does not share folders with this virtual machine");
        guestrpc_close(&channel);
        return DOS64_E_BAD_NETWORK_PATH;
    }

    connected = true;
    dos64k_log("vmhgfs: %s, packets of %lu bytes",
               client.session ? "an HGFS version 4 session" : "HGFS version 3, without a session",
               (unsigned long)client.max_packet);
    return 0;
}

/** hgfsfs's reconnection: the channel and the session opened again. */
static bool reconnect(void *context)
{
    (void)context;
    disconnect();
    return connect() == 0;
}

static uint64_t milliseconds(void) { return dos64k_ticks(); }

static mount *free_mount(void)
{
    for(int i = 0; i < MOUNTS; i++)
        if(!mounts[i].used)
        {
            base_memset(&mounts[i], 0, sizeof(mounts[i]));
            return &mounts[i];
        }

    return NULL;
}

static mount *attached_by(const char *name)
{
    for(int i = 0; i < MOUNTS; i++)
        if(mounts[i].used && !base_strcasecmp(mounts[i].attached, name)) return &mounts[i];

    return NULL;
}

/** The volume was unmounted: the drive goes, and with the last one the channel. */
static void unmounted(void *context)
{
    mount *m = context;

    dos64k_log("vmhgfs: %s detached", m->name);
    m->used = false;

    if(--attached_count == 0) disconnect();
}

/** Copies what the kernel gives with FSA_ATTACH, NET's dos64_net_use, its name ended. */
static int use_of(const void *pParm, unsigned long length, dos64_net_use *use)
{
    if(!pParm || length < sizeof(*use)) return ERROR_INVALID_PARAMETER;

    base_memcpy(use, pParm, sizeof(*use));

    if(use->size < sizeof(*use)) return ERROR_INVALID_PARAMETER;

    use->unc[sizeof(use->unc) - 1] = '\0';
    return 0;
}

/**
 * Reads ".host:/share/dir" or "vmware://share/dir" into the host's path "share\dir" in @p path, "" for ".host:/" and
 * "vmware:///": false when it is not such a name. @p label gets the share's name.
 */
static bool parse_name(const char *name, char *path, size_t size, char *label, size_t label_size)
{
    const char *p;

    if(!base_strncasecmp(name, URL, 9))
        p = name + 9;
    else if(!base_strncasecmp(name, HOST, 6) && name[6] == '/')
        p = name + 6;
    else
        return false;

    size_t n = 0;

    while(*p == '/') p++;

    for(; *p; p++)
    {
        if(*p == '\\') return false;

        // Slashes in a row are one; those at the end, none.
        if(*p == '/' && (n == 0 || path[n - 1] == '\\' || !p[1] || p[1] == '/')) continue;

        if(n + 1 >= size) return false;

        path[n++] = *p == '/' ? '\\' : *p;
    }

    while(n && path[n - 1] == '\\') n--;

    path[n] = '\0';

    size_t share = 0;

    while(path[share] && path[share] != '\\') share++;

    if(share >= label_size) share = label_size - 1;

    base_memcpy(label, path, share);
    label[share] = '\0';

    if(!share) base_strlcpy(label, "VMware", label_size);

    return true;
}

/** Attaches a drive: the folder's volume the VPB @p pvpfsd's. */
static int attach_volume(char *pDev, struct vpfsd *pvpfsd, const dos64_net_use *use)
{
    if(!pvpfsd) return ERROR_INVALID_PARAMETER;

    mount *m = free_mount();

    if(!m) return ERROR_TOO_MANY_OPEN_FILES;

    char path[HGFS_NAME_MAX], label[64];

    if(!parse_name(use->unc, path, sizeof(path), label, sizeof(label))) return DOS64_E_BAD_NETWORK_PATH;

    int error = connect();

    if(error) return error;

    base_strlcpy(m->name, use->unc, sizeof(m->name));
    base_strlcpy(m->attached, pDev, sizeof(m->attached));

    hgfsfs_host host = {dos64k_alloc,    dos64k_free, milliseconds, dos64k_local_time,
                        dos64k_utc_time, reconnect,   unmounted,    m};
    fs_volume  *volume;
    fs_status   status = hgfsfs_mount(&client, path, label, &host, &volume);

    // The channel lost since the last drive went, as when the machine was suspended: once more.
    if(status == FS_NOT_READY && reconnect(NULL)) status = hgfsfs_mount(&client, path, label, &host, &volume);

    if(status != FS_OK)
    {
        dos64k_log("vmhgfs: %s: %s", use->unc, fs_status_text(status));

        if(!attached_count) disconnect();

        return status == FS_LOCKED      ? DOS64_E_NETWORK_ACCESS_DENIED
               : status == FS_NOT_READY ? DOS64_E_BAD_NETWORK_PATH
                                        : DOS64_E_BAD_NETWORK_NAME;
    }

    m->used = true;
    attached_count++;

    // The adapter has it from now on, and its release unmounts it.
    if(fsd_adopt(volume, pvpfsd, 0))
    {
        fs_unmount(volume);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    dos64k_log("vmhgfs: %s is %s", pDev, m->name);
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
    info.connected = connected;
    info.dialect   = client.session ? 0x0400 : 0x0300;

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

    // A shared folder is a drive; VMware shares no printers.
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
            // The volume goes, and with the last drive the channel.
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

/** UNC names are SMB's alone: VMHGFS.IFS, without FSA_UNC, takes none. */
DOS64_FSD_EXPORT int FS_VERIFYUNCNAME(unsigned short flag, char *pName) { return fsd_verifyuncname(flag, pName); }

// FS_FSCTL's redirector functions: NET VIEW lists the shared folders.

/** NET VIEW .host:: the folders that fit in @p pData, and in @p *plenDataIO the bytes all of them take. */
static int view(const char *pParm, unsigned long lenParm, char *pData, unsigned long lenData, unsigned long *plenDataIO)
{
    dos64_net_use use;
    int           error = use_of(pParm, lenParm, &use);

    if(error) return error;

    if(base_strcasecmp(use.unc, HOST) && base_strcasecmp(use.unc, HOST "/") && base_strcasecmp(use.unc, URL) &&
       base_strcasecmp(use.unc, URL "/"))
        return DOS64_E_BAD_NETWORK_PATH;

    if((error = connect())) return error;

    dos64_net_share *shares = (dos64_net_share *)(void *)pData;
    uint32_t         max = (uint32_t)(lenData / sizeof(dos64_net_share)), count = 0, search;
    uint32_t         status = hgfs_search_open(&client, "", &search);

    if(status == HGFS_STATUS_LOST && reconnect(NULL)) status = hgfs_search_open(&client, "", &search);

    if(status == HGFS_STATUS_SUCCESS)
    {
        char name[FS_NAME_MAX];

        for(uint32_t index = 0;; index++)
        {
            hgfs_attr a;

            status = hgfs_search_read(&client, search, index, &a, name, sizeof(name));

            if(status == HGFS_STATUS_NAME_TOO_LONG) continue;

            if(status != HGFS_STATUS_SUCCESS || !name[0]) break;

            if(!base_strcmp(name, ".") || !base_strcmp(name, "..")) continue;

            if(count < max)
            {
                dos64_net_share *s = &shares[count];

                base_memset(s, 0, sizeof(*s));
                base_strlcpy(s->name, name, sizeof(s->name));
                base_strlcpy(s->remark, "VMware shared folder", sizeof(s->remark));
                s->type = DOS64_SHARE_DISK;
            }

            count++;
        }

        hgfs_search_close(&client, search);
    }

    if(!attached_count) disconnect();

    if(status != HGFS_STATUS_SUCCESS)
    {
        dos64k_log("vmhgfs: the shared folders: %s", hgfs_status_name(status));
        return DOS64_E_BAD_NETWORK_PATH;
    }

    // More than fit is told by the bytes they take, which the kernel finds too many for the buffer.
    if(plenDataIO) *plenDataIO = count * (unsigned long)sizeof(dos64_net_share);

    return 0;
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
            // The host has neither a clock to ask over HGFS nor a password.
            return ERROR_NOT_SUPPORTED;
        default:
            return fsd_fsctl(pArgDat, iArgType, func, pParm, lenParm, plenParmIO, pData, lenData, plenDataIO);
    }
}

// The entry points: the adapter's.

DOS64_FSD_EXPORT int FS_OPENCREATE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                   struct sffsi *psffsi, struct sffsd *psffsd, unsigned long ulOpenMode,
                                   unsigned short usOpenFlag, unsigned short *pusAction, unsigned short usAttr,
                                   char *pcEABuf, unsigned short *pfgenflag)
{
    if(pfgenflag) *pfgenflag = 0;

    // A device the kernel attached has no current directory: VMHGFS attaches none.
    if(!pcdfsi) return ERROR_NOT_SUPPORTED;

    return fsd_opencreate(pcdfsi, pcdfsd, pName, iCurDirEnd, psffsi, psffsd, ulOpenMode, usOpenFlag, pusAction, usAttr,
                          pcEABuf, pfgenflag);
}

DOS64_FSD_EXPORT int FS_CLOSE(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{ return fsd_close(type, IOflag, psffsi, psffsd); }

DOS64_FSD_EXPORT int FS_COMMIT(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{ return fsd_commit(type, IOflag, psffsi, psffsd); }

DOS64_FSD_EXPORT int FS_READ(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                             unsigned short IOflag)
{ return fsd_read(psffsi, psffsd, pData, pLen, IOflag); }

DOS64_FSD_EXPORT int FS_WRITE(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                              unsigned short IOflag)
{ return fsd_write(psffsi, psffsd, pData, pLen, IOflag); }

DOS64_FSD_EXPORT int FS_CHGFILEPTRL(struct sffsi *psffsi, struct sffsd *psffsd, long long offset, unsigned short type,
                                    unsigned short IOflag)
{ return fsd_chgfileptrl(psffsi, psffsd, offset, type, IOflag); }

DOS64_FSD_EXPORT int FS_FILEINFO(unsigned short flag, struct sffsi *psffsi, struct sffsd *psffsd, unsigned short level,
                                 char *pData, unsigned short cbData, unsigned short IOflag)
{ return fsd_fileinfo(flag, psffsi, psffsd, level, pData, cbData, IOflag); }

DOS64_FSD_EXPORT int FS_NEWSIZEL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned long long len,
                                 unsigned short IOflag)
{ return fsd_newsizel(psffsi, psffsd, len, IOflag); }

DOS64_FSD_EXPORT int FS_FILELOCKSL(struct sffsi *psffsi, struct sffsd *psffsd, struct filelockl *pUnLockRange,
                                   struct filelockl *pLockRange, unsigned long timeout, unsigned long flags)
{ return fsd_filelocksl(psffsi, psffsd, pUnLockRange, pLockRange, timeout, flags); }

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

DOS64_FSD_EXPORT int FS_INIT(char *szParm, const dos64_driver_info *pInfo, void *pMiniFSD, unsigned short usInstance)
{
    (void)pMiniFSD, (void)pInfo;

    // It takes no parameters: the folders are NET USE's.
    for(const char *s = szParm ? szParm : ""; *s; s++)
        if(*s != ' ' && *s != '\t')
        {
            dos64k_print("VMHGFS.IFS: takes no parameters; NET USE X: .host:/share connects a shared folder");
            return ERROR_INVALID_PARAMETER;
        }

    if(!in_vmware() || !guestrpc_present(&backdoor))
    {
        dos64k_print("VMHGFS.IFS: this is not a VMware virtual machine; the driver is not loaded");
        return ERROR_NOT_SUPPORTED;
    }

    if(!usInstance) dos64k_print("VMHGFS.IFS: VMware's shared folders as drives, for NET USE X: .host:/share");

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