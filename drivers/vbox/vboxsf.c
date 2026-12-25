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
 * @file vboxsf.c
 * @brief VBOXSF.IFS: VirtualBox's shared folders as drives, through HGCM on the VMM device, as an installable file
 * system (D392, D400).
 *
 * A remote file system driver (FSA_REMOTE, FSA_LOCK), loaded by IFS= or DEVLOAD in a VirtualBox virtual machine: it
 * finds the VMM device (PCI 80EE:CAFE), tells it the guest's interface version, and connects to the host's shared
 * folders service, asking for UTF-8 names. The kernel attaches a drive to it with FS_ATTACH for
 * `NET USE X: vboxsf://folder`, a directory below the folder allowed after it; the folder is mapped with a backslash as
 * its delimiter, and vboxsffs makes a volume of it, which drivers/fs's adapter serves. Every drive shares the one
 * client and the one block of device memory its requests are built in, as the kernel runs one file system call at a
 * time.
 *
 * UNC names, `\\server\share`, are SMB's alone, as the user decided: VBOXSF.IFS has no FSA_UNC, and its drives are
 * reached by their letters. NET VIEW `vboxsf://` lists the folders the host shares, with the drive letter the host
 * suggests for those it mounts by itself; no drive is attached but by NET USE.
 */

#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/ifs.h>
#include <dos64/syscalls.h>
#include <nls/codepage.h>
#include "fsd.h"
#include "shflcall.h"
#include "vboxsffs.h"

#define MOUNTS      26
#define DATA_BYTES  (64 * 1024)  ///< The largest read or write a request passes.
#define MEMORY      (VMMDEV_REQUEST_AREA + DATA_BYTES)
#define FOLDERS_MAX 64  ///< Folders the host shares, at most, as VirtualBox has them.
#define SCHEME      "vboxsf://"

typedef struct
{
    bool     used;
    char     attached[260];  ///< What the kernel attached it by: "X:".
    char     name[260];      ///< As NET USE named it.
    char     folder[256];    ///< UTF-8, as the host spells it.
    uint32_t root;           ///< SHFL_FN_MAP_FOLDER's.
} mount;

static mount       mounts[MOUNTS];
static vmmdev_link link;
static shfl_client client;
static uint16_t    port;
static bool        ready;  ///< The device was found and the service connected.

DOS64_FSD_EXPORT char          FS_NAME[] = "VBOXSF";
DOS64_FSD_EXPORT unsigned long FS_ATTRIBUTE =
    FSA_REMOTE | FSA_LOCK | FSA_LVL7 | FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);

/// The device.

/** Writes @p value to the I/O port @p port: vmmport.c's, a fake of the tests' on the host. */
void vmmdev_out32(uint16_t port, uint32_t value);

static void submit(void *context, uint64_t physical)
{
    (void)context;
    vmmdev_out32((uint16_t)(port + VMMDEV_PORT_REQUEST), (uint32_t)physical);
}

static void pause(void *context)
{
    (void)context;
    __asm__ volatile("pause");
}

/** Finds the VMM device and takes it: its I/O ports in @p io. False when this is not a VirtualBox machine. */
static bool find_device(uint16_t *io)
{
    dos64_pci_info info;

    for(uint32_t index = 0; dos64k_pci_get(index, &info) == 0; index++)
    {
        if(info.vendor_id != VMMDEV_VENDOR_ID || info.device_id != VMMDEV_DEVICE_ID) continue;

        uint64_t address, size;
        bool     is_io;

        if(!dos64k_pci_bar(index, 0, &address, &size, &is_io) || !is_io || address > 0xFFFF)
        {
            dos64k_log("vboxsf: the VMM device has no I/O ports");
            return false;
        }

        if(!dos64k_pci_claim(index))
        {
            dos64k_log("vboxsf: another driver has the VMM device");
            return false;
        }

        dos64k_pci_enable(index);
        *io = (uint16_t)address;
        return true;
    }

    return false;
}

static uint16_t active_codepage(void)
{
    uint16_t number = 437;

    FSH_QSYSINFO(QSI_CODEPAGE, &number, sizeof(number));
    return number;
}

/// Names: text of the code page, and %XX escapes of UTF-8, as UTF-8.

static int hex(char c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

/**
 * Converts @p length bytes of @p text into UTF-8 in @p out: the code page's characters, and each %XX the byte it stands
 * for, which is UTF-8's. False when an escape is broken, the UTF-8 is malformed or it does not fit.
 */
static bool to_utf8(const char *text, size_t length, char *out, size_t size)
{
    const nls_codepage *codepage = nls_codepage_find(active_codepage());
    size_t              at       = 0;

    if(!codepage) codepage = nls_codepage_find(437);

    for(size_t i = 0; i < length;)
    {
        char     bytes[4];
        size_t   count;
        uint32_t character;

        if(text[i] == '%')
        {
            int high = i + 1 < length ? hex(text[i + 1]) : -1;
            int low  = i + 2 < length ? hex(text[i + 2]) : -1;

            if(high < 0 || low < 0) return false;

            bytes[0] = (char)(high << 4 | low);
            count    = 1;
            i += 3;
        }
        else if((uint8_t)text[i] < 0x80)
        {
            bytes[0] = text[i++];
            count    = 1;
        }
        else
        {
            size_t used = nls_codepage_decode(codepage, NULL, text + i, length - i, &character);

            i += used ? used : 1;
            count = nls_utf8_encode(character, bytes);
        }

        if(at + count >= size) return false;

        base_memcpy(out + at, bytes, count);
        at += count;
    }

    out[at] = 0;

    for(size_t i = 0; i < at;)
    {
        uint32_t character;
        size_t   used = nls_utf8_decode(out + i, at - i, &character);

        if(!used) return false;

        i += used;
    }

    return true;
}

/** A folder's UTF-8 name in the code page, for NET VIEW: a character it lacks is a question mark. */
static void to_codepage(const char *utf8, char *out, size_t size)
{
    const nls_codepage *codepage = nls_codepage_find(active_codepage());
    size_t              at       = 0;

    if(!codepage) codepage = nls_codepage_find(437);

    for(size_t i = 0, length = base_strlen(utf8); i < length && at + 3 < size;)
    {
        char   bytes[2];
        size_t count = 0, used = nls_codepage_encode_utf8(codepage, NULL, utf8 + i, length - i, bytes, &count);

        if(!used)
        {
            uint32_t character;

            used     = nls_utf8_decode(utf8 + i, length - i, &character);
            used     = used ? used : 1;
            bytes[0] = '?';
            count    = 1;
        }

        base_memcpy(out + at, bytes, count);
        at += count;
        i += used;
    }

    out[at] = 0;
}

/**
 * Reads NET's name, vboxsf://folder[/path], into the folder's name and the path below it, UTF-8, backslashes between
 * the path's names; with @p host_only, vboxsf:// alone. An error code of DOS64's, or 0.
 */
static int parse_name(const char *text, bool host_only, char *folder, size_t folder_size, char *path, size_t path_size)
{
    if(base_strncasecmp(text, SCHEME, sizeof(SCHEME) - 1)) return DOS64_E_BAD_NETWORK_PATH;

    const char *name   = text + sizeof(SCHEME) - 1;
    const char *slash  = base_strchr(name, '/');
    size_t      length = slash ? (size_t)(slash - name) : base_strlen(name);

    if(host_only) return length || (slash && slash[1]) ? DOS64_E_BAD_NETWORK_PATH : 0;

    if(!length || !to_utf8(name, length, folder, folder_size)) return DOS64_E_BAD_NETWORK_NAME;

    path[0] = 0;

    if(!slash) return 0;

    char rest[SHFL_PATH_MAX];

    if(!to_utf8(slash + 1, base_strlen(slash + 1), rest, sizeof(rest))) return DOS64_E_BAD_NETWORK_NAME;

    // "dir/sub/": slashes become backslashes, and empty names are dropped.
    size_t at = 0;

    for(const char *p = rest; *p;)
    {
        const char *end = p;

        while(*end && *end != '/' && *end != '\\') end++;

        size_t part = (size_t)(end - p);

        if(part)
        {
            if(at + part + 2 > path_size) return DOS64_E_BAD_NETWORK_NAME;

            if(at) path[at++] = '\\';

            base_memcpy(path + at, p, part);
            at += part;
        }

        p = *end ? end + 1 : end;
    }

    path[at] = 0;
    return 0;
}

/// Drives.

static void end(mount *m)
{
    if(m->root != SHFL_ROOT_NIL) shfl_unmap_folder(&client, m->root);

    base_memset(m, 0, sizeof(*m));
    m->root = SHFL_ROOT_NIL;
}

/** The volume was unmounted: the folder is unmapped. */
static void unmounted(void *context)
{
    mount *m = context;

    dos64k_log("vboxsf: %s detached", m->name);
    end(m);
}

static mount *free_mount(void)
{
    for(int i = 0; i < MOUNTS; i++)
        if(!mounts[i].used)
        {
            base_memset(&mounts[i], 0, sizeof(mounts[i]));
            mounts[i].root = SHFL_ROOT_NIL;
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

/** Copies what the kernel gives with FSA_ATTACH, NET's dos64_net_use, its strings ended. */
static int use_of(const void *pParm, unsigned long length, dos64_net_use *use)
{
    if(!pParm || length < sizeof(*use)) return ERROR_INVALID_PARAMETER;

    base_memcpy(use, pParm, sizeof(*use));

    if(use->size < sizeof(*use)) return ERROR_INVALID_PARAMETER;

    use->unc[sizeof(use->unc) - 1]           = '\0';
    use->user[sizeof(use->user) - 1]         = '\0';
    use->password[sizeof(use->password) - 1] = '\0';
    return 0;
}

static uint64_t milliseconds(void) { return dos64k_ticks(); }

static void refused(void *context, const char *what, const char *path, int32_t rc)
{
    const mount *m = context;

    dos64k_log("vboxsf: %s: %s \\%s refused (%ld)", m->name, what, path, (long)rc);
}

/**
 * Makes the volume of @p m's folder, its root @p path below it as the host spells it ("" for the folder's); the
 * @p drive's unmount unmaps the folder.
 */
static fs_status make_volume(mount *m, const char *path, bool drive, fs_volume **volume)
{
    vboxsffs_options options = {m->folder, path, m->root};
    vboxsffs_host    host    = {dos64k_alloc,
                                dos64k_free,
                                milliseconds,
                                dos64k_local_time,
                                dos64k_utc_time,
                                refused,
                                drive ? unmounted : NULL,
                                m};

    return vboxsffs_mount(&client, &options, &host, volume);
}

/** The host's spelling of @p path (UTF-8, backslashes) below the folder, found without regard to case. */
static fs_status spelled(mount *m, const char *path, char *out, size_t size)
{
    fs_volume *volume;
    fs_status  status = make_volume(m, "", false, &volume);

    if(status != FS_OK) return status;

    char     walk[SHFL_PATH_MAX + 1], named[SHFL_PATH_MAX + 1];
    fs_entry entry;

    walk[0] = '\\';
    base_strlcpy(walk + 1, path, sizeof(walk) - 1);
    status = fs_walk_named(volume, walk, &entry, named, sizeof(named));

    if(status == FS_OK && !(entry.attributes & FS_ATTR_DIRECTORY)) status = FS_NOT_DIRECTORY;

    if(status == FS_OK) base_strlcpy(out, named[0] == '\\' ? named + 1 : named, size);

    // The folder stays mapped: only this volume goes.
    fs_unmount(volume);
    return status;
}

/** Attaches a drive: the folder mapped, its volume the VPB @p pvpfsd's. */
static int attach_folder(char *pDev, struct vpfsd *pvpfsd, const dos64_net_use *use)
{
    mount *m = free_mount();
    char   path[SHFL_PATH_MAX], exact[SHFL_PATH_MAX];
    int    error;

    if(!m) return ERROR_TOO_MANY_OPEN_FILES;

    if(!pvpfsd) return ERROR_INVALID_PARAMETER;

    if((error = parse_name(use->unc, false, m->folder, sizeof(m->folder), path, sizeof(path)))) return error;

    int32_t rc = shfl_map_folder(&client, m->folder, true, &m->root);

    if(rc < 0)
    {
        dos64k_log("vboxsf: the host shares no folder %s (%ld)", m->folder, (long)rc);
        m->root = SHFL_ROOT_NIL;
        return rc == VERR_ACCESS_DENIED || rc == VERR_PERMISSION_DENIED ? DOS64_E_NETWORK_ACCESS_DENIED
                                                                        : DOS64_E_BAD_NETWORK_NAME;
    }

    base_strlcpy(m->name, use->unc, sizeof(m->name));
    m->used = true;  // From here, end() lets it go.

    fs_status status = FS_OK;

    exact[0] = 0;

    if(path[0]) status = spelled(m, path, exact, sizeof(exact));

    fs_volume *volume = NULL;

    if(status == FS_OK) status = make_volume(m, exact, true, &volume);

    if(status != FS_OK)
    {
        dos64k_log("vboxsf: %s cannot be read (%s)", m->name, fs_status_text(status));
        end(m);
        return status == FS_NOT_FOUND || status == FS_NOT_DIRECTORY ? DOS64_E_BAD_NETWORK_NAME
               : status == FS_READ_ONLY                             ? DOS64_E_NETWORK_ACCESS_DENIED
                                                                    : DOS64_E_BAD_NETWORK_PATH;
    }

    base_strlcpy(m->attached, pDev, sizeof(m->attached));

    // The adapter has it from now on, and its release unmounts it, which unmaps the folder.
    if(fsd_adopt(volume, pvpfsd, 0))
    {
        fs_unmount(volume);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    dos64k_log("vboxsf: %s is %s, root %lu", pDev, m->name, (unsigned long)m->root);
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
    info.connected = 1;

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

    // A folder is a drive; there are no printers.
    if(!base_strncasecmp(pDev, "\\DEV\\", 5)) return ERROR_NOT_SUPPORTED;

    switch(flag)
    {
        case FSA_ATTACH:
        {
            dos64_net_use use;
            int           error = use_of(pParm, pLen ? *pLen : 0, &use);

            if(!error && !ready) error = ERROR_NOT_READY;

            if(!error && attached_by(pDev)) error = DOS64_E_ALREADY_ASSIGNED;

            if(!error) error = attach_folder(pDev, pvpfsd, &use);

            base_memset(&use, 0, sizeof(use));
            return error;
        }
        case FSA_DETACH:
            // The volume goes, which unmaps its folder.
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

/** UNC names are SMB's alone: VBOXSF.IFS, without FSA_UNC, takes none. */
DOS64_FSD_EXPORT int FS_VERIFYUNCNAME(unsigned short flag, char *pName) { return fsd_verifyuncname(flag, pName); }

/** NET VIEW vboxsf://: the folders that fit in @p pData, and in @p *plenDataIO the bytes all of them take. */
static int view(const char *pParm, unsigned long lenParm, char *pData, unsigned long lenData, unsigned long *plenDataIO)
{
    dos64_net_use use;
    char          folder[2], path[2];
    int           error = use_of(pParm, lenParm, &use);

    if(!error) error = parse_name(use.unc, true, folder, sizeof(folder), path, sizeof(path));

    if(!error && !ready) error = ERROR_NOT_READY;

    if(error) return error;

    uint32_t roots[FOLDERS_MAX], count = 0;
    int32_t  rc = shfl_query_mappings(&client, false, roots, FOLDERS_MAX, &count);

    if(rc < 0) return DOS64_E_BAD_NETWORK_PATH;

    if(count > FOLDERS_MAX) count = FOLDERS_MAX;

    dos64_net_share *shares = (dos64_net_share *)(void *)pData;
    size_t           max    = lenData / sizeof(dos64_net_share);

    for(uint32_t i = 0; i < count && i < max; i++)
    {
        char     name[256], mount_point[64];
        uint64_t flags = 0;
        bool     info =
            shfl_query_map_info(&client, roots[i], name, sizeof(name), mount_point, sizeof(mount_point), &flags) >= 0;

        if(!info && shfl_query_map_name(&client, roots[i], name, sizeof(name)) < 0) base_strlcpy(name, "?", 2);

        base_memset(&shares[i], 0, sizeof(shares[i]));
        to_codepage(name, shares[i].name, sizeof(shares[i].name));
        shares[i].type = DOS64_SHARE_DISK;

        if(!info) continue;

        char *remark = shares[i].remark;

        if(flags & SHFL_MIF_AUTO_MOUNT)
        {
            base_strlcpy(remark, "Mounted by itself", sizeof(shares[i].remark));

            // The letter the host suggests, "X:" or "X".
            char letter = mount_point[0] & ~0x20;

            if(letter >= 'A' && letter <= 'Z' && (!mount_point[1] || (mount_point[1] == ':' && !mount_point[2])))
            {
                char on[8] = {' ', 'o', 'n', ' ', letter, ':', 0};

                base_strlcat(remark, on, sizeof(shares[i].remark));
            }
        }

        if(!(flags & SHFL_MIF_WRITABLE))
            base_strlcat(remark, remark[0] ? ", read-only" : "Read-only", sizeof(shares[i].remark));
    }

    if(plenDataIO) *plenDataIO = count * (unsigned long)sizeof(dos64_net_share);

    return 0;
}

DOS64_FSD_EXPORT int FS_FSCTL(union argdat *pArgDat, unsigned short iArgType, unsigned short func, char *pParm,
                              unsigned long lenParm, unsigned long *plenParmIO, char *pData, unsigned long lenData,
                              unsigned long *plenDataIO)
{
    if(func == FSCTL_FUNC_NET_VIEW) return view(pParm, lenParm, pData, lenData, plenDataIO);

    // VirtualBox has no server clock or passwords to give NET TIME or NET PASSWORD.
    if(func == FSCTL_FUNC_NET_SERVER_TIME || func == FSCTL_FUNC_NET_PASSWORD) return ERROR_NOT_SUPPORTED;

    return fsd_fsctl(pArgDat, iArgType, func, pParm, lenParm, plenParmIO, pData, lenData, plenDataIO);
}

// The entry points: the adapter's, but for what an open, a commit and the start add.

/** @p error, the adapter's, or the DOS error vboxsffs kept where the adapter made a general failure of it. */
static int passed(int error)
{
    int kept = vboxsffs_take_error();

    return error == ERROR_GEN_FAILURE && kept ? kept : error;
}

#define PASSED(call) (vboxsffs_take_error(), passed(call))

DOS64_FSD_EXPORT int FS_OPENCREATE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                   struct sffsi *psffsi, struct sffsd *psffsd, unsigned long ulOpenMode,
                                   unsigned short usOpenFlag, unsigned short *pusAction, unsigned short usAttr,
                                   char *pcEABuf, unsigned short *pfgenflag)
{
    if(pfgenflag) *pfgenflag = 0;

    // A device the kernel attached has no current directory: VBOXSF attaches none.
    if(!pcdfsi) return ERROR_NOT_SUPPORTED;

    int error = PASSED(fsd_opencreate(pcdfsi, pcdfsd, pName, iCurDirEnd, psffsi, psffsd, ulOpenMode, usOpenFlag,
                                      pusAction, usAttr, pcEABuf, pfgenflag));

    // The size and times the open found, which a listing kept a moment may not have yet.
    fs_file *file = error ? NULL : fsd_file_of(psffsd);

    if(file)
    {
        uint64_t size;
        fs_time  c, m, a;

        vboxsffs_attributes(file, &size, &c, &m, &a);

        if(pusAction && *pusAction == FILE_TRUNCATED) size = 0;

        psffsi->sfi_sizel = (long long)size;

        if(m.year)
        {
            psffsi->sfi_ctime = (dos64_time){c.year, c.month, c.day, c.hour, c.minute, c.second, c.hundredths};
            psffsi->sfi_mtime = (dos64_time){m.year, m.month, m.day, m.hour, m.minute, m.second, m.hundredths};
            psffsi->sfi_atime = (dos64_time){a.year, a.month, a.day, a.hour, a.minute, a.second, a.hundredths};
        }
    }

    return error;
}

DOS64_FSD_EXPORT int FS_CLOSE(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{ return fsd_close(type, IOflag, psffsi, psffsd); }

DOS64_FSD_EXPORT int FS_COMMIT(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{
    (void)type, (void)IOflag, (void)psffsi;

    fs_file *file = fsd_file_of(psffsd);

    return file ? vboxsffs_commit(file) : 0;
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
{
    return PASSED(
        fsd_findfirst(pcdfsi, pcdfsd, pName, iCurDirEnd, attr, pfsfsi, pfsfsd, pData, cbData, pcMatch, level, flags));
}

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
{ return PASSED(fsd_fsinfo(flag, hVPB, pData, cbData, level)); }

DOS64_FSD_EXPORT int FS_INIT(char *szParm, const dos64_driver_info *pInfo, void *pMiniFSD, unsigned short usInstance)
{
    (void)pMiniFSD, (void)pInfo, (void)usInstance;

    // It takes no parameters: a drive's folder is NET USE's.
    for(const char *s = szParm ? szParm : ""; *s; s++)
        if(*s != ' ' && *s != '\t')
        {
            dos64k_print("VBOXSF.IFS: takes no parameters; NET USE names the folder");
            return ERROR_INVALID_PARAMETER;
        }

    for(int i = 0; i < MOUNTS; i++) mounts[i].root = SHFL_ROOT_NIL;

    if(!find_device(&port))
    {
        dos64k_print("VBOXSF.IFS: no VirtualBox VMM device: DOS64 is not running in a VirtualBox virtual machine");
        return ERROR_NOT_READY;
    }

    link.submit  = submit;
    link.pause   = pause;
    link.context = NULL;
    link.size    = MEMORY;
    link.memory  = dos64k_dma_alloc(MEMORY, &link.physical);

    if(!link.memory) return ERROR_NOT_ENOUGH_MEMORY;

    // The request port takes 32 bits: the memory must be below 4 GiB, as the kernel gives it.
    if(link.physical + MEMORY > 0x100000000ull)
    {
        dos64k_dma_free(link.memory, MEMORY);
        link.memory = NULL;
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    vmmdev_host_version version;
    int32_t             rc = vmmdev_report_guest(&link);

    if(rc >= 0) rc = vmmdev_get_host_version(&link, &version);

    if(rc >= 0 && !(version.features & VMMDEV_HVF_PAGE_LIST))
    {
        dos64k_print("VBOXSF.IFS: VirtualBox %u.%u is too old: shared folders need VirtualBox 3.0 or later",
                     version.major, version.minor);
        rc = VERR_NOT_SUPPORTED;
    }

    if(rc >= 0 && (rc = shfl_connect(&client, &link)) < 0)
        dos64k_print("VBOXSF.IFS: the host's shared folders service does not answer (%ld)", (long)rc);
    else if(rc < 0)
        dos64k_log("vboxsf: the VMM device refused the guest's report (%ld)", (long)rc);

    if(rc < 0)
    {
        dos64k_dma_free(link.memory, MEMORY);
        link.memory = NULL;
        return ERROR_NOT_READY;
    }

    ready = true;
    dos64k_print("VBOXSF.IFS: VirtualBox %u.%u.%u's shared folders, for NET USE X: vboxsf://folder", version.major,
                 version.minor, version.build);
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
{ return fsd_copy(flag, pcdfsi, pcdfsd, pSrc, iSrcCurDirEnd, pDst, iDstCurDirEnd, nameType); }