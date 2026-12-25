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
 * @file btrfsifs.c
 * @brief BTRFS.IFS: btrfs volumes, read only, as an installable file system (D392, D395).
 *
 * A local FSD: FS_MOUNT takes the volumes that hold btrfs, and every other entry point is the adapter's
 * (drivers/fs/fsd.c), over btrfsfs.c's lib/fs file system on the reader. Each IFS= line naming the driver is an
 * instance, which shows the subvolume its parameters ask for:
 *
 * - no parameter: the volume's default subvolume, as Linux mounts it;
 * - /SUBVOL:path: the subvolume of that path from the top level, as Linux's subvol= option names it ("@home");
 * - /SUBVOLID:n: the subvolume of that ID, 5 for the top level, as Linux's subvolid= option.
 *
 * An instance refuses a volume that has not the subvolume it asks for, so that several IFS= lines give one disk a
 * drive for each subvolume they name.
 *
 * A volume over several devices: each of its devices that the kernel offers is a member, kept while its VPB is, and
 * each shows the whole volume, as Linux mounts such a volume from any of its devices. The other devices are read
 * through the members of the same volume, whichever VPB has them: one not offered yet fails its reads until it is,
 * and GRUB looks for it again at each read that needs it.
 *
 * The kernel runs one operation at a time, so the reader, whose last error is GRUB's global, is never entered twice.
 */

#include <stdbool.h>
#include <stdint.h>

#include <base/string.h>
#include <dos64/ifs.h>
#include <nls/codepage.h>

#include "btrfsfs.h"
#include "fsd.h"

#define INSTANCES  32     ///< As many as the kernel's poll holds.
#define SUPERBLOCK 65536  ///< Where a btrfs device's superblock is.
#define MAX_OTHERS 63     ///< The other devices a volume may have that are read.

DOS64_FSD_EXPORT char          FS_NAME[]    = "BTRFS";
DOS64_FSD_EXPORT unsigned long FS_ATTRIBUTE = FSA_LVL7 | FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);

/** What an instance shows. */
static struct
{
    bool     made;
    uint64_t subvolume;  ///< By its ID; 0 for the default one, unless @c path names it.
    char     path[256];  ///< By its path from the top level; "" when it is not named so.
} instances[INSTANCES];

/** A device of a btrfs volume, as a VPB has it. */
typedef struct member
{
    unsigned short hvpb;
    uint8_t        fsid[16];
    uint64_t       devid;
    uint32_t       bsize;
    uint64_t       sectors;
    struct member *next;
} member;

static member *members;  ///< Every device mounted, of every volume.

struct mounted;

/** One of a volume's other devices, as the reader reads it: the member it stands for is found at its first read. */
typedef struct
{
    struct mounted *volume;
    uint64_t        devid;  ///< The member's device ID, 0 until one is found.
} other;

/** A VPB this driver mounted. */
typedef struct mounted
{
    unsigned short  hvpb;
    member         *self;
    other           others[MAX_OTHERS];
    unsigned        other_count;
    struct mounted *next;
} mounted;

static mounted *mounts;

static uint8_t superblock[4096];  ///< One operation at a time: one buffer does.

void *btrfs_allocate(size_t size) { return dos64k_alloc(size); }

void btrfs_free(void *pointer) { dos64k_free(pointer); }

// Zstandard falls back to the C library's allocator where it is given none, which the reader always gives it; a driver
// has no C library, so those it would call are the kernel's.

void *malloc(size_t size);
void *calloc(size_t count, size_t size);
void  free(void *pointer);

void *malloc(size_t size) { return dos64k_alloc(size); }

void *calloc(size_t count, size_t size)
{
    size_t total;
    void  *block = __builtin_mul_overflow(count, size, &total) ? NULL : dos64k_alloc(total);

    if(block) base_memset(block, 0, total);

    return block;
}

void free(void *pointer) { dos64k_free(pointer); }

static uint64_t get64(const uint8_t *p)
{
    uint64_t value;

    base_memcpy(&value, p, sizeof(value));
    return value;
}

static int64_t local_time(int64_t utc) { return dos64k_local_time(utc); }

static const nls_codepage *active_codepage(void)
{
    unsigned short number = 437;

    FSH_QSYSINFO(QSI_CODEPAGE, &number, sizeof(number));

    const nls_codepage *codepage = nls_codepage_find(number);

    return codepage ? codepage : nls_codepage_find(437);
}

/** What follows @p name, written in any case, at the start of @p word; NULL when the word is not that switch. */
static const char *switch_value(const char *word, const char *name)
{
    for(; *name; word++, name++)
        if(base_toupper((unsigned char)*word) != *name) return NULL;

    return word;
}

DOS64_FSD_EXPORT int FS_INIT(char *szParm, const dos64_driver_info *pInfo, void *pMiniFSD, unsigned short usInstance)
{
    (void)pInfo, (void)pMiniFSD;

    if(usInstance >= INSTANCES)
    {
        dos64k_print("BTRFS.IFS: no more than %d IFS= lines", INSTANCES);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    base_memset(&instances[usInstance], 0, sizeof(instances[0]));

    bool by_id = false;

    for(char *p = szParm; p && *p;)
    {
        while(*p == ' ' || *p == '\t') p++;

        if(!*p) break;

        char *word = p;

        while(*p && *p != ' ' && *p != '\t') p++;

        if(*p) *p++ = '\0';

        const char *value;

        if((value = switch_value(word, "/SUBVOL:")) && *value &&
           base_strlcpy(instances[usInstance].path, value, sizeof(instances[0].path)) < sizeof(instances[0].path))
            continue;

        if((value = switch_value(word, "/SUBVOLID:")) && *value)
        {
            uint64_t id = 0;

            for(; *value >= '0' && *value <= '9' && id < 1000000000000000000ull; value++)
                id = id * 10 + (uint64_t)(*value - '0');

            if(!*value && id)
            {
                instances[usInstance].subvolume = id;
                by_id                           = true;
                continue;
            }
        }

        // Refused, the driver saying nothing, as the kernel tells the user (D279).
        dos64k_log("BTRFS.IFS: invalid parameter %s", word);
        return ERROR_INVALID_PARAMETER;
    }

    if(by_id && instances[usInstance].path[0])
    {
        dos64k_log("BTRFS.IFS: /SUBVOL: and /SUBVOLID: name the subvolume twice");
        return ERROR_INVALID_PARAMETER;
    }

    instances[usInstance].made = true;
    if(instances[usInstance].path[0])
        dos64k_log("BTRFS.IFS: instance %u shows subvolume %s", usInstance, instances[usInstance].path);
    else if(instances[usInstance].subvolume)
        dos64k_log("BTRFS.IFS: instance %u shows subvolume %llu", usInstance,
                   (unsigned long long)instances[usInstance].subvolume);
    else
        dos64k_log("BTRFS.IFS: instance %u shows the default subvolume", usInstance);

    return 0;
}

/** The member of volume @p fsid that is device @p devid, or NULL. */
static member *member_of(const uint8_t fsid[16], uint64_t devid)
{
    for(member *m = members; m; m = m->next)
        if(m->devid == devid && !base_memcmp(m->fsid, fsid, 16)) return m;

    return NULL;
}

/** Whether every device of the volume of @p v is a member, or as many as are read. */
static bool complete(const mounted *v)
{
    unsigned found = 0;

    for(const member *m = members; m; m = m->next)
    {
        if(base_memcmp(m->fsid, v->self->fsid, 16)) continue;

        // A device two instances mounted is a member twice: it is counted once.
        bool again = false;

        for(const member *n = members; n != m && !again; n = n->next)
            again = n->devid == m->devid && !base_memcmp(n->fsid, m->fsid, 16);

        if(!again) found++;
    }

    return found >= 1 + v->other_count;
}

/** Reads sectors of the volume's own device, through its VPB. */
static bool own_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    unsigned long done = count;

    return !FSH_DOVOLIO(DVIO_OPREAD, DVIO_ALLOWFAIL | DVIO_ALLOWRETRY, (unsigned short)(uintptr_t)context, buffer,
                        &done, sector) &&
           done == count;
}

/** Reads sectors, of the volume's own device's size, of another of its devices: 0, or 1 when it cannot. */
static int other_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    other         *o   = context;
    const mounted *v   = o->volume;
    const member  *own = v->self;

    // The first member found of the volume that is neither its own device nor another's of the others.
    for(member *m = members; !o->devid && m; m = m->next)
    {
        if(m->devid == own->devid || base_memcmp(m->fsid, own->fsid, 16)) continue;

        bool taken = false;

        for(unsigned i = 0; i < v->other_count && !taken; i++) taken = v->others[i].devid == m->devid;

        if(!taken) o->devid = m->devid;
    }

    const member *m = o->devid ? member_of(own->fsid, o->devid) : NULL;

    if(!m) return 1;

    uint64_t at = sector * own->bsize, length = (uint64_t)count * own->bsize;

    if(at % m->bsize || length % m->bsize || at / m->bsize + length / m->bsize > m->sectors) return 1;

    unsigned long wanted = (unsigned long)(length / m->bsize), done = wanted;

    return FSH_DOVOLIO(DVIO_OPREAD, DVIO_ALLOWFAIL | DVIO_ALLOWRETRY, m->hvpb, buffer, &done, at / m->bsize) ||
           done != wanted;
}

/** Forgets the VPB @p hvpb: its member, and its other devices. */
static void forget(unsigned short hvpb)
{
    for(mounted **link = &mounts; *link; link = &(*link)->next)
        if((*link)->hvpb == hvpb)
        {
            mounted *gone = *link;

            *link = gone->next;

            for(member **m = &members; *m; m = &(*m)->next)
                if(*m == gone->self)
                {
                    *m = gone->self->next;
                    break;
                }

            dos64k_free(gone->self);
            dos64k_free(gone);
            return;
        }
}

/** Makes the VPB a member of its volume: 0, or ERROR_VOLUME_NOT_MOUNTED when it holds no btrfs. */
static int join(struct vpfsi *pvpfsi, unsigned short hVPB, mounted **out)
{
    uint32_t      bsize = (uint32_t)pvpfsi->vpi_bsize;
    unsigned long count = sizeof(superblock) / bsize;

    if(bsize < 512 || bsize > 4096 || (bsize & (bsize - 1)) || pvpfsi->vpi_totsec < (SUPERBLOCK + 4096) / bsize)
        return ERROR_VOLUME_NOT_MOUNTED;

    if(FSH_DOVOLIO(DVIO_OPREAD, DVIO_ALLOWFAIL, hVPB, superblock, &count, SUPERBLOCK / bsize))
        return ERROR_VOLUME_NOT_MOUNTED;

    if(base_memcmp(superblock + 0x40, "_BHRfS_M", 8)) return ERROR_VOLUME_NOT_MOUNTED;

    mounted *v = dos64k_alloc(sizeof(*v));
    member  *m = dos64k_alloc(sizeof(*m));

    if(!v || !m)
    {
        dos64k_free(v);
        dos64k_free(m);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    base_memset(v, 0, sizeof(*v));
    base_memset(m, 0, sizeof(*m));
    base_memcpy(m->fsid, superblock + 0x20, 16);
    m->hvpb    = hVPB;
    m->devid   = get64(superblock + 0xC9);
    m->bsize   = bsize;
    m->sectors = pvpfsi->vpi_totsec;
    m->next    = members;
    members    = m;

    uint64_t devices = get64(superblock + 0x88);

    v->hvpb        = hVPB;
    v->self        = m;
    v->other_count = devices > 1 ? (devices - 1 > MAX_OTHERS ? MAX_OTHERS : (unsigned)(devices - 1)) : 0;
    v->next        = mounts;
    mounts         = v;

    for(unsigned i = 0; i < v->other_count; i++) v->others[i].volume = v;

    *out = v;
    return 0;
}

DOS64_FSD_EXPORT int FS_MOUNT(unsigned short flag, struct vpfsi *pvpfsi, struct vpfsd *pvpfsd, unsigned short hVPB,
                              char *pBoot)
{
    if(flag != MOUNT_MOUNT)
    {
        int error = fsd_mount(&btrfsfs_driver, flag, pvpfsi, pvpfsd, hVPB, pBoot);

        if(flag == MOUNT_RELEASE) forget(hVPB);

        return error;
    }

    unsigned short instance = pvpfsi->vpi_instance;
    mounted       *v;

    if(instance >= INSTANCES || !instances[instance].made) return ERROR_VOLUME_NOT_MOUNTED;

    int error = join(pvpfsi, hVPB, &v);

    if(error) return error;

    btrfs_device others[MAX_OTHERS];

    for(unsigned i = 0; i < v->other_count; i++)
        others[i] = (btrfs_device){other_read, &v->others[i], 1ull << 52, (uint32_t)pvpfsi->vpi_bsize};

    fs_device       device  = {.sector_size = (uint32_t)pvpfsi->vpi_bsize,
                               .sectors     = pvpfsi->vpi_totsec,
                               .read_only   = true,
                               .read        = own_read,
                               .context     = (void *)(uintptr_t)hVPB,
                               .allocate    = dos64k_alloc,
                               .free        = dos64k_free,
                               .codepage    = active_codepage()};
    btrfsfs_options options = {.subvolume      = instances[instance].subvolume,
                               .subvolume_path = instances[instance].path,
                               .others         = others,
                               .other_count    = v->other_count,
                               .local_time     = local_time,
                               .put_off =
                                   !complete(v) && !instances[instance].path[0] && !instances[instance].subvolume};
    fs_volume      *volume;
    fs_status       status = btrfsfs_mount(&device, &options, &volume);

    if(status != FS_OK)
    {
        dos64k_log("BTRFS.IFS: instance %u does not mount the volume of drive %c: (%s)", instance,
                   'A' + pvpfsi->vpi_drive, fs_status_text(status));
        // A device that fails is the kernel's error; a device of the volume not there yet is no error of this one.
        bool failed = status == FS_IO_ERROR && complete(v);

        forget(hVPB);
        return failed ? ERROR_GEN_FAILURE : ERROR_VOLUME_NOT_MOUNTED;
    }

    fs_volume_info info;
    btrfs_info     btrfs;

    volume->driver->info(volume, &info);
    btrfsfs_info(volume, &btrfs);
    pvpfsi->vpi_vid = info.serial ? info.serial : 1;
    base_strlcpy(pvpfsi->vpi_text, info.label, sizeof(pvpfsi->vpi_text));
    pvpfsi->vpi_flags |= VPI_READONLY;

    if((error = fsd_adopt(volume, pvpfsd, hVPB)))
    {
        fs_unmount(volume);
        forget(hVPB);
        return error;
    }

    if(btrfsfs_is_mounted(volume))
        dos64k_log("BTRFS.IFS: instance %u mounts \"%s\", subvolume %llu, device %llu of %llu", instance, info.label,
                   (unsigned long long)btrfs.subvolume, (unsigned long long)v->self->devid,
                   (unsigned long long)btrfs.devices);
    else
        dos64k_log("BTRFS.IFS: instance %u takes \"%s\", device %llu of %u, mounted once its other devices are there",
                   instance, info.label, (unsigned long long)v->self->devid, v->other_count + 1);
    return 0;
}

// Every other entry point is the adapter's.

DOS64_FSD_EXPORT int FS_ATTACH(unsigned short flag, char *pDev, struct vpfsd *pvpfsd, struct cdfsd *pcdfsd, void *pParm,
                               unsigned short *pLen)
{ return fsd_attach(flag, pDev, pvpfsd, pcdfsd, pParm, pLen); }

DOS64_FSD_EXPORT int FS_CHDIR(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pDir,
                              unsigned short iCurDirEnd)
{ return fsd_chdir(flag, pcdfsi, pcdfsd, pDir, iCurDirEnd); }

DOS64_FSD_EXPORT int FS_CHGFILEPTRL(struct sffsi *psffsi, struct sffsd *psffsd, long long offset, unsigned short type,
                                    unsigned short IOflag)
{ return fsd_chgfileptrl(psffsi, psffsd, offset, type, IOflag); }

DOS64_FSD_EXPORT int FS_CLOSE(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{ return fsd_close(type, IOflag, psffsi, psffsd); }

DOS64_FSD_EXPORT int FS_COMMIT(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{ return fsd_commit(type, IOflag, psffsi, psffsd); }

DOS64_FSD_EXPORT int FS_COPY(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc,
                             unsigned short iSrcCurDirEnd, char *pDst, unsigned short iDstCurDirEnd,
                             unsigned short nameType)
{ return fsd_copy(flag, pcdfsi, pcdfsd, pSrc, iSrcCurDirEnd, pDst, iDstCurDirEnd, nameType); }

DOS64_FSD_EXPORT int FS_DELETE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pFile, unsigned short iCurDirEnd)
{ return fsd_delete(pcdfsi, pcdfsd, pFile, iCurDirEnd); }

DOS64_FSD_EXPORT void FS_EXIT(unsigned short uid, unsigned long long pid, unsigned short pdb)
{ fsd_exit(uid, pid, pdb); }

DOS64_FSD_EXPORT int FS_FILEATTRIBUTE(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                      unsigned short iCurDirEnd, unsigned short *pAttr)
{ return fsd_fileattribute(flag, pcdfsi, pcdfsd, pName, iCurDirEnd, pAttr); }

DOS64_FSD_EXPORT int FS_FILEINFO(unsigned short flag, struct sffsi *psffsi, struct sffsd *psffsd, unsigned short level,
                                 char *pData, unsigned short cbData, unsigned short IOflag)
{ return fsd_fileinfo(flag, psffsi, psffsd, level, pData, cbData, IOflag); }

DOS64_FSD_EXPORT int FS_FILELOCKSL(struct sffsi *psffsi, struct sffsd *psffsd, struct filelockl *pUnLockRange,
                                   struct filelockl *pLockRange, unsigned long timeout, unsigned long flags)
{ return fsd_filelocksl(psffsi, psffsd, pUnLockRange, pLockRange, timeout, flags); }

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

DOS64_FSD_EXPORT int FS_FSCTL(union argdat *pArgDat, unsigned short iArgType, unsigned short func, char *pParm,
                              unsigned long lenParm, unsigned long *plenParmIO, char *pData, unsigned long lenData,
                              unsigned long *plenDataIO)
{ return fsd_fsctl(pArgDat, iArgType, func, pParm, lenParm, plenParmIO, pData, lenData, plenDataIO); }

DOS64_FSD_EXPORT int FS_FSINFO(unsigned short flag, unsigned short hVPB, char *pData, unsigned short cbData,
                               unsigned short level)
{ return fsd_fsinfo(flag, hVPB, pData, cbData, level); }

DOS64_FSD_EXPORT int FS_IOCTL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned short cat, unsigned short func,
                              char *pParm, unsigned long lenMaxParm, unsigned long *plenInOutParm, char *pData,
                              unsigned long lenMaxData, unsigned long *plenInOutData)
{ return fsd_ioctl(psffsi, psffsd, cat, func, pParm, lenMaxParm, plenInOutParm, pData, lenMaxData, plenInOutData); }

DOS64_FSD_EXPORT int FS_MKDIR(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                              char *pEABuf, unsigned short flags)
{ return fsd_mkdir(pcdfsi, pcdfsd, pName, iCurDirEnd, pEABuf, flags); }

DOS64_FSD_EXPORT int FS_MOVE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc, unsigned short iSrcCurDirEnd,
                             char *pDst, unsigned short iDstCurDirEnd, unsigned short flags)
{ return fsd_move(pcdfsi, pcdfsd, pSrc, iSrcCurDirEnd, pDst, iDstCurDirEnd, flags); }

DOS64_FSD_EXPORT int FS_NEWSIZEL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned long long len,
                                 unsigned short IOflag)
{ return fsd_newsizel(psffsi, psffsd, len, IOflag); }

DOS64_FSD_EXPORT int FS_OPENCREATE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                   struct sffsi *psffsi, struct sffsd *psffsd, unsigned long ulOpenMode,
                                   unsigned short usOpenFlag, unsigned short *pusAction, unsigned short usAttr,
                                   char *pcEABuf, unsigned short *pfgenflag)
{
    return fsd_opencreate(pcdfsi, pcdfsd, pName, iCurDirEnd, psffsi, psffsd, ulOpenMode, usOpenFlag, pusAction, usAttr,
                          pcEABuf, pfgenflag);
}

DOS64_FSD_EXPORT int FS_PATHINFO(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                 unsigned short iCurDirEnd, unsigned short level, char *pData, unsigned short cbData)
{ return fsd_pathinfo(flag, pcdfsi, pcdfsd, pName, iCurDirEnd, level, pData, cbData); }

DOS64_FSD_EXPORT int FS_PROCESSNAME(char *pNameBuf) { return fsd_processname(pNameBuf); }

DOS64_FSD_EXPORT int FS_READ(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                             unsigned short IOflag)
{ return fsd_read(psffsi, psffsd, pData, pLen, IOflag); }

DOS64_FSD_EXPORT int FS_RMDIR(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd)
{ return fsd_rmdir(pcdfsi, pcdfsd, pName, iCurDirEnd); }

DOS64_FSD_EXPORT int FS_SHUTDOWN(unsigned short type, unsigned long reserved) { return fsd_shutdown(type, reserved); }

DOS64_FSD_EXPORT int FS_VERIFYUNCNAME(unsigned short flag, char *pName) { return fsd_verifyuncname(flag, pName); }

DOS64_FSD_EXPORT int FS_WRITE(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                              unsigned short IOflag)
{ return fsd_write(psffsi, psffsd, pData, pLen, IOflag); }