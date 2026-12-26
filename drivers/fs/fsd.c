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
 * @file fsd.c
 * @brief The adapter from OS/2's FS_* entry points to lib/fs's file systems (D392).
 *
 * Names come canonical, "C:\DIR\FILE", and are walked on the volume from the backslash. A directory's search returns
 * "." and ".." in every directory but the root, as the disk has them or, where it keeps none (exFAT), made from the
 * directory and its parent. A file's id is its entry's place: its directory and its position in it, which every name
 * of the file shares.
 */

#include <base/string.h>
#include <fs/password.h>
#include <fs/path.h>
#include <nls/codepage.h>

#include "fsd.h"

/** A volume: in its VPB's vpfsd, a pointer to this. */
typedef struct fsd_volume
{
    fs_volume         *volume;
    unsigned short     hvpb;
    bool               removed;  ///< Its medium went: nothing is written to it any more.
    struct fsd_volume *next;
} fsd_volume;

/** An open file: in its sffsd. */
typedef struct
{
    fs_volume *volume;
    fs_file   *file;
    fs_entry   entry;
} fsd_open;

#define DOT_NONE   0  ///< The directory's own entries come next.
#define DOT_SELF   1  ///< "." comes next, made by the adapter.
#define DOT_PARENT 2  ///< ".." comes next, made by the adapter.

#define POSITION_SELF   0xFFFFFFFFFFFFFFFEull  ///< The position of a "." the adapter made.
#define POSITION_PARENT 0xFFFFFFFFFFFFFFFDull  ///< The position of a ".." the adapter made.

/** A search: in its fsfsd. */
typedef struct
{
    fs_volume     *volume;
    fs_dir        *dir;
    fs_entry       directory;
    fs_entry       parent;  ///< The directory's own parent, for a ".." the adapter makes.
    bool           root;
    bool           begun;   ///< The first entry was read: whether the disk keeps "." is known.
    bool           made;    ///< The disk keeps no "." and "..": the adapter made them.
    int            dots;    ///< DOT_*.
    bool           peeked;  ///< @c next holds the entry read to see whether the disk keeps ".".
    fs_entry       next;
    unsigned short attr;
    char           pattern[FS_NAME_MAX];
} fsd_search;

static fsd_volume *volumes;  ///< Every volume the adapter has, for FSCTL_FUNC_CODEPAGE.

int fsd_error(fs_status status)
{
    switch(status)
    {
        case FS_OK:
            return 0;
        case FS_END:
            return ERROR_NO_MORE_FILES;
        case FS_NOT_FOUND:
            return ERROR_FILE_NOT_FOUND;
        case FS_NOT_DIRECTORY:
            return ERROR_PATH_NOT_FOUND;
        case FS_IS_DIRECTORY:
        case FS_LOCKED:
            return ERROR_ACCESS_DENIED;
        case FS_EXISTS:
            return ERROR_FILE_EXISTS;
        case FS_NOT_EMPTY:
            return ERROR_DIR_NOT_EMPTY;
        case FS_NO_SPACE:
            return ERROR_DISK_FULL;
        case FS_READ_ONLY:
            return ERROR_WRITE_PROTECT;
        case FS_NAME_INVALID:
            return ERROR_INVALID_NAME;
        case FS_NO_MEMORY:
            return ERROR_NOT_ENOUGH_MEMORY;
        case FS_UNSUPPORTED:
            return ERROR_NOT_SUPPORTED;
        case FS_NOT_READY:
            return ERROR_NOT_READY;
        case FS_BAD_PASSWORD:
            return ERROR_INVALID_PASSWORD;
        case FS_SHARING_VIOLATION:
            return ERROR_SHARING_VIOLATION;
        case FS_LOCK_VIOLATION:
            return ERROR_LOCK_VIOLATION;
        case FS_NOT_FS:
            return ERROR_VOLUME_NOT_MOUNTED;
        case FS_IO_ERROR:
        case FS_CORRUPT:
        default:
            return ERROR_GEN_FAILURE;
    }
}

static fsd_volume **work_of(struct vpfsd *pvpfsd) { return (fsd_volume **)(void *)pvpfsd->vpi_work; }

/** The volume of a VPB, or NULL. */
static fs_volume *volume_of(unsigned short hVPB)
{
    struct vpfsi *fsi;
    struct vpfsd *fsd;

    if(FSH_GETVOLPARM(hVPB, &fsi, &fsd) || !*work_of(fsd)) return NULL;

    return (*work_of(fsd))->volume;
}

static fsd_open **open_of(struct sffsd *psffsd) { return (fsd_open **)(void *)psffsd->sfd_work; }

fs_file *fsd_file_of(struct sffsd *psffsd)
{
    fsd_open *o = psffsd ? *open_of(psffsd) : NULL;

    return o ? o->file : NULL;
}

static fsd_search **search_of(struct fsfsd *pfsfsd) { return (fsd_search **)(void *)pfsfsd->fsd_work; }

/** The length of a UNC name's "\\\\server\\share", or 0 for a name with a drive. */
static size_t share_length(const char *name)
{
    if(name[0] != '\\' || name[1] != '\\') return 0;

    const char *share = base_strchr(name + 2, '\\');
    const char *end   = share ? base_strchr(share + 1, '\\') : NULL;

    return share ? end ? (size_t)(end - name) : base_strlen(name) : base_strlen(name);
}

/**
 * The length of a canonical name's root: "C:", or a UNC name's share, "\\\\SERVER\\SHARE". A share's name may hold
 * more than one name when its FSD told the kernel so (an NFS export's path), and the kernel gives its end in the
 * cdfsi's cdi_end, with the share's root as cdi_curdir; without @p cdi, or when the name is not on that share, it is
 * the first name after the server.
 */
static size_t root_length(const char *name, const struct cdfsi *cdi)
{
    if(name[0] && name[1] == ':') return 2;

    size_t first = share_length(name);

    if(!first || !cdi) return first;

    size_t end = cdi->cdi_end, length = base_strlen(name);

    if(end > first && end <= length && (name[end] == '\\' || !name[end]) &&
       !base_strncasecmp(name, cdi->cdi_curdir, end))
        return end;

    return first;
}

/**
 * The part of a canonical name the volume walks: "\DIR\FILE" of "C:\DIR\FILE" or of "\\\\SERVER\\SHARE\\DIR\\FILE",
 * the share's end as @p cdi tells it (root_length()).
 */
static const char *on_volume(const char *name, const struct cdfsi *cdi)
{
    name += root_length(name, cdi);

    return *name ? name : "\\";
}

/** Splits @p name into its directory, which @p dir gets, and its last name, which it returns; NULL for a root. */
static const char *split(const char *name, const struct cdfsi *cdi, char *dir, size_t size)
{
    const char *path = on_volume(name, cdi);
    const char *last = base_strrchr(path, '\\');

    if(!last || !last[1]) return NULL;

    size_t length = (size_t)(last - path);

    if(length + 1 >= size) return NULL;

    if(!length) length = 1;

    base_memcpy(dir, path, length);
    dir[length] = '\0';
    return last + 1;
}

/** Finds the directory a name is in; ERROR_PATH_NOT_FOUND when any of it is not there. */
static int walk_parent(fs_volume *v, const struct cdfsi *cdi, const char *name, fs_entry *dir, const char **last)
{
    char path[FS_PATH_MAX];

    if(!(*last = split(name, cdi, path, sizeof(path)))) return ERROR_ACCESS_DENIED;

    fs_status status = fs_walk(v, path, dir);

    if(status == FS_OK && !(dir->attributes & FS_ATTR_DIRECTORY)) status = FS_NOT_DIRECTORY;

    return fsd_error(status == FS_NOT_FOUND ? FS_NOT_DIRECTORY : status);
}

/** Walks a name; a directory missing on the way is ERROR_PATH_NOT_FOUND. */
static int walk(fs_volume *v, const struct cdfsi *cdi, const char *name, fs_entry *entry)
{
    fs_status status = fs_walk(v, on_volume(name, cdi), entry);

    return fsd_error(status);
}

static unsigned long long file_id(const fs_entry *e)
{
    if(e->position >> 32 == 0 && e->parent >> 32 == 0) return e->parent << 32 | e->position;

    // Places too far for 32 bits each are mixed, as FNV-1a would.
    unsigned long long hash = 0xCBF29CE484222325ull;

    hash = (hash ^ e->parent) * 0x100000001B3ull;
    return (hash ^ e->position) * 0x100000001B3ull;
}

static dos64_time time_out(const fs_time *t)
{ return (dos64_time){t->year, t->month, t->day, t->hour, t->minute, t->second, t->hundredths}; }

static fs_time time_in(const dos64_time *t)
{ return (fs_time){t->year, t->month, t->day, t->hour, t->minute, t->second, t->hundredths}; }

static void status_out(const fs_entry *e, FILESTATUS_DOS64 *fs)
{
    base_memset(fs, 0, sizeof(*fs));
    fs->ftCreation    = time_out(&e->created);
    fs->ftLastAccess  = time_out(&e->accessed);
    fs->ftLastWrite   = time_out(&e->modified);
    fs->cbFile        = e->attributes & FS_ATTR_DIRECTORY ? 0 : e->size;
    fs->cbFileAlloc   = fs->cbFile;
    fs->ullFileId     = file_id(e);
    fs->attrFile      = e->attributes;
    fs->usDrDosRights = e->drdos_rights;
    fs->usDrDosHash   = e->drdos_hash;
    base_strlcpy(fs->szShortName, e->short_name, sizeof(fs->szShortName));
}

// The volume's device: its VPB's sectors, through FSH_DOVOLIO.

static bool device_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    unsigned long done = count;

    return !FSH_DOVOLIO(DVIO_OPREAD, DVIO_ALLOWFAIL | DVIO_ALLOWRETRY, (unsigned short)(uintptr_t)context, buffer,
                        &done, sector) &&
           done == count;
}

#ifndef FSD_MINI

static bool device_write(void *context, uint64_t sector, uint32_t count, const void *buffer)
{
    unsigned long done = count;

    return !FSH_DOVOLIO(DVIO_OPWRITE, DVIO_ALLOWFAIL | DVIO_ALLOWRETRY, (unsigned short)(uintptr_t)context,
                        (void *)buffer, &done, sector) &&
           done == count;
}

static void device_now(fs_time *time)
{
    dos64_date_time now;

    base_memset(time, 0, sizeof(*time));

    if(dos64k_date_time(&now)) *time = (fs_time){now.year, now.month, now.day, now.hour, now.minute, now.second, 0};
}

#endif

static const nls_codepage *active_codepage(void)
{
    unsigned short number = 437;

    FSH_QSYSINFO(QSI_CODEPAGE, &number, sizeof(number));

    const nls_codepage *codepage = nls_codepage_find(number);

    return codepage ? codepage : nls_codepage_find(437);
}

/** A number for a volume whose file system keeps no serial number: its first sector's bytes, hashed. */
static unsigned long hash_bytes(const uint8_t *bytes, size_t length)
{
    unsigned long hash = 2166136261u;

    for(size_t i = 0; i < length; i++) hash = (hash ^ bytes[i]) * 16777619u;

    return hash ? hash : 1;
}

/**
 * The volume's number: a FAT boot sector's jump, OEM name, BPB, serial number and label, without the labels, which
 * LABEL changes, hashed, as the kernel told diskettes apart; others' serial numbers, or their first sector's hash.
 */
static unsigned long volume_id(const fs_driver *driver, const fs_volume_info *info, const uint8_t *boot,
                               unsigned long size)
{
    if(driver && !base_strcmp(driver->name, "FAT") && size >= 90)
    {
        uint8_t identity[90];

        base_memcpy(identity, boot, sizeof(identity));
        base_memset(identity + 43, 0, 11);
        base_memset(identity + 71, 0, 11);
        return hash_bytes(identity, sizeof(identity));
    }

    return info->serial ? info->serial : hash_bytes(boot, size);
}

static int keep_volume(fs_volume *v, struct vpfsd *pvpfsd, unsigned short hVPB)
{
    fsd_volume *kept = dos64k_alloc(sizeof(*kept));

    if(!kept) return ERROR_NOT_ENOUGH_MEMORY;

    *kept            = (fsd_volume){v, hVPB, false, volumes};
    volumes          = kept;
    *work_of(pvpfsd) = kept;
    return 0;
}

static void forget_volume(fsd_volume *gone)
{
    for(fsd_volume **link = &volumes; *link; link = &(*link)->next)
        if(*link == gone)
        {
            *link = gone->next;
            break;
        }

    dos64k_free(gone);
}

int fsd_mount(const fs_driver *driver, unsigned short flag, struct vpfsi *pvpfsi, struct vpfsd *pvpfsd,
              unsigned short hVPB, char *pBoot)
{
    fsd_volume *kept = *work_of(pvpfsd);

    if(flag == MOUNT_VOL_REMOVED)
    {
        if(kept) kept->removed = true;

        return 0;
    }

    if(flag == MOUNT_RELEASE)
    {
        if(!kept) return 0;

        // What the volume keeps in memory goes to its disk, unless the disk went.
        if(!kept->removed && kept->volume->driver->flush) kept->volume->driver->flush(kept->volume);

        fs_unmount(kept->volume);
        forget_volume(kept);
        *work_of(pvpfsd) = NULL;
        return 0;
    }

    if(flag != MOUNT_MOUNT) return ERROR_NOT_SUPPORTED;

    fs_device device = {.sector_size = (uint32_t)pvpfsi->vpi_bsize,
                        .sectors     = pvpfsi->vpi_totsec,
                        .read_only   = (pvpfsi->vpi_flags & VPI_READONLY) != 0,
                        .read        = device_read,
                        .context     = (void *)(uintptr_t)hVPB,
                        .allocate    = dos64k_alloc,
                        .free        = dos64k_free,
                        .codepage    = active_codepage()};
#ifndef FSD_MINI
    // A mini driver writes nothing: it has no way to the disk's sectors but to read them.
    device.write = device_write;
    device.now   = device_now;
#endif
    const fs_driver *only[] = {driver, NULL};
    fs_volume       *v;
    fs_status        status = fs_mount(&device, only, &v);

    if(status != FS_OK) return status == FS_IO_ERROR ? ERROR_GEN_FAILURE : ERROR_VOLUME_NOT_MOUNTED;

    fs_volume_info info;

    base_memset(&info, 0, sizeof(info));
    v->driver->info(v, &info);
    pvpfsi->vpi_vid = volume_id(driver, &info, (const uint8_t *)pBoot, pvpfsi->vpi_bsize);
    base_strlcpy(pvpfsi->vpi_text, info.label, sizeof(pvpfsi->vpi_text));

    int error = keep_volume(v, pvpfsd, hVPB);

    if(error) fs_unmount(v);

    return error;
}

int fsd_adopt(fs_volume *volume, struct vpfsd *pvpfsd, unsigned short hVPB)
{
    fs_set_codepage(volume, active_codepage());
    return keep_volume(volume, pvpfsd, hVPB);
}

int fsd_attach(unsigned short flag, char *pDev, struct vpfsd *pvpfsd, struct cdfsd *pcdfsd, void *pParm,
               unsigned short *pLen)
{
    (void)flag, (void)pDev, (void)pvpfsd, (void)pcdfsd, (void)pParm, (void)pLen;

    return ERROR_NOT_SUPPORTED;
}

int fsd_chdir(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pDir, unsigned short iCurDirEnd)
{
    (void)pcdfsd, (void)iCurDirEnd;

    if(flag == CD_FREE) return 0;

    fs_volume *v = volume_of(pcdfsi->cdi_hVPB);
    fs_entry   entry;

    if(!v) return ERROR_INVALID_DRIVE;

    int error = walk(v, pcdfsi, flag == CD_VERIFY ? pcdfsi->cdi_curdir : pDir, &entry);

    if(!error && !(entry.attributes & FS_ATTR_DIRECTORY)) error = ERROR_PATH_NOT_FOUND;

    return error == ERROR_FILE_NOT_FOUND ? ERROR_PATH_NOT_FOUND : error;
}

int fsd_chgfileptrl(struct sffsi *psffsi, struct sffsd *psffsd, long long offset, unsigned short type,
                    unsigned short IOflag)
{
    (void)psffsd, (void)IOflag;

    long long base = type == CFP_RELBEGIN ? 0 : type == CFP_RELCUR ? psffsi->sfi_positionl : psffsi->sfi_sizel;

    if(type > CFP_RELEND) return ERROR_INVALID_FUNCTION;

    if(base + offset < 0) return ERROR_SEEK;

    psffsi->sfi_positionl = base + offset;
    return 0;
}

#ifndef FSD_MINI
/** Writes to the entry the times the program set (ST_P*), which closing or committing stamps over. */
static void keep_times(const fsd_open *o, const struct sffsi *psffsi)
{
    unsigned char kept = psffsi->sfi_tstamp & (ST_PCREAT | ST_PWRITE | ST_PREAD);

    if(kept && o->volume->driver->set_times)
    {
        fs_time c = time_in(&psffsi->sfi_ctime), w = time_in(&psffsi->sfi_mtime), a = time_in(&psffsi->sfi_atime);

        o->volume->driver->set_times(o->volume, &o->entry, (kept & ST_PCREAT) ? &c : NULL,
                                     (kept & ST_PWRITE) ? &w : NULL, (kept & ST_PREAD) ? &a : NULL);
    }
}

/**
 * Makes an open file's entry what the file is now, with the times the program set over the ones the commit stamped;
 * nothing where the entry is always the file's.
 */
static int commit_entry(const fsd_open *o, const struct sffsi *psffsi)
{
    if(!o->volume->driver->file_commit) return 0;

    fs_status status = o->volume->driver->file_commit(o->file);

    if(status == FS_OK) keep_times(o, psffsi);

    return fsd_error(status);
}
#endif

int fsd_close(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{
    (void)IOflag;

    fsd_open *o = *open_of(psffsd);

    if(!o) return 0;

#ifndef FSD_MINI
    // Closing a handle of a file that other handles keep open commits it, as DOS's close of a duplicated handle did.
    if(type != FS_CL_FORSYS) return commit_entry(o, psffsi);

    o->volume->driver->file_close(o->file);

    // The times the program set go to the entry after it closed, as closing stamps a written file.
    keep_times(o, psffsi);
#else
    (void)psffsi;

    if(type != FS_CL_FORSYS) return 0;

    o->volume->driver->file_close(o->file);
#endif

    dos64k_free(o);
    *open_of(psffsd) = NULL;
    return 0;
}

int fsd_commit(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{
    (void)type, (void)IOflag;

    fsd_open *o = *open_of(psffsd);

    if(!o) return 0;

#ifndef FSD_MINI
    // The file's entry, as closing it would write it, then what the volume keeps.
    int error = commit_entry(o, psffsi);

    if(error) return error;
#else
    (void)psffsi;
#endif

    return o->volume->driver->flush ? fsd_error(o->volume->driver->flush(o->volume)) : 0;
}

int fsd_copy(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc, unsigned short iSrcCurDirEnd,
             char *pDst, unsigned short iDstCurDirEnd, unsigned short nameType)
{
    (void)flag, (void)pcdfsi, (void)pcdfsd, (void)pSrc, (void)iSrcCurDirEnd, (void)pDst, (void)iDstCurDirEnd;
    (void)nameType;

    return ERROR_CANNOT_COPY;
}

int fsd_delete(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pFile, unsigned short iCurDirEnd)
{
    (void)pcdfsd, (void)iCurDirEnd;

    fs_volume *v = volume_of(pcdfsi->cdi_hVPB);
    fs_entry   entry;

    if(!v) return ERROR_INVALID_DRIVE;

    int error = walk(v, pcdfsi, pFile, &entry);

    if(error) return error;

    if(entry.attributes & FS_ATTR_DIRECTORY) return ERROR_ACCESS_DENIED;

    return v->driver->remove ? fsd_error(v->driver->remove(v, &entry)) : ERROR_WRITE_PROTECT;
}

void fsd_exit(unsigned short uid, unsigned long long pid, unsigned short pdb) { (void)uid, (void)pid, (void)pdb; }

int fsd_fileattribute(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                      unsigned short iCurDirEnd, unsigned short *pAttr)
{
    (void)pcdfsd, (void)iCurDirEnd;

    fs_volume *v = volume_of(pcdfsi->cdi_hVPB);
    fs_entry   entry;

    if(!v) return ERROR_INVALID_DRIVE;

    int error = walk(v, pcdfsi, pName, &entry);

    if(error) return error;

    if(flag == FA_RETRIEVE)
    {
        *pAttr = entry.attributes;
        return 0;
    }

    if(flag != FA_SET) return ERROR_INVALID_FUNCTION;

    if(!v->driver->set_attributes) return ERROR_WRITE_PROTECT;

    return fsd_error(v->driver->set_attributes(v, &entry, (uint8_t)*pAttr));
}

/** Sets an entry's times and attributes from a FIL_DOS64 record: a year of 0 leaves a time as it is. */
static int set_status(fs_volume *v, const fs_entry *entry, const FILESTATUS_DOS64 *fs)
{
    fs_time c = time_in(&fs->ftCreation), w = time_in(&fs->ftLastWrite), a = time_in(&fs->ftLastAccess);

    if(c.year || w.year || a.year)
    {
        if(!v->driver->set_times) return ERROR_WRITE_PROTECT;

        fs_status status = v->driver->set_times(v, entry, c.year ? &c : NULL, w.year ? &w : NULL, a.year ? &a : NULL);

        if(status != FS_OK) return fsd_error(status);
    }

    uint8_t wanted = (uint8_t)(fs->attrFile & (FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_ARCHIVE));
    uint8_t had    = entry->attributes & (FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_ARCHIVE);

    if(wanted == had) return 0;

    return v->driver->set_attributes ? fsd_error(v->driver->set_attributes(v, entry, wanted)) : ERROR_WRITE_PROTECT;
}

int fsd_fileinfo(unsigned short flag, struct sffsi *psffsi, struct sffsd *psffsd, unsigned short level, char *pData,
                 unsigned short cbData, unsigned short IOflag)
{
    (void)IOflag;

    fsd_open *o = *open_of(psffsd);

    if(!o) return ERROR_INVALID_HANDLE;

    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    if(cbData < sizeof(FILESTATUS_DOS64)) return ERROR_BUFFER_OVERFLOW;

    FILESTATUS_DOS64 fs;

    if(flag == FI_RETRIEVE)
    {
        status_out(&o->entry, &fs);
        fs.cbFile = fs.cbFileAlloc = (unsigned long long)psffsi->sfi_sizel;
        base_memcpy(pData, &fs, sizeof(fs));
        return 0;
    }

    if(flag != FI_SET) return ERROR_INVALID_FUNCTION;

#ifdef FSD_MINI
    // A mini driver changes nothing.
    return ERROR_WRITE_PROTECT;
#else
    base_memcpy(&fs, pData, sizeof(fs));

    int error = set_status(o->volume, &o->entry, &fs);

    // The open file's entry keeps what was set, which closing writes again.
    if(!error && fs.ftCreation.year) o->entry.created = time_in(&fs.ftCreation);
    if(!error && fs.ftLastWrite.year) o->entry.modified = time_in(&fs.ftLastWrite);
    if(!error && fs.ftLastAccess.year) o->entry.accessed = time_in(&fs.ftLastAccess);

    return error;
#endif
}

int fsd_filelocksl(struct sffsi *psffsi, struct sffsd *psffsd, struct filelockl *pUnLockRange,
                   struct filelockl *pLockRange, unsigned long timeout, unsigned long flags)
{
    (void)psffsi, (void)timeout, (void)flags;

    fsd_open         *o     = *open_of(psffsd);
    struct filelockl *range = pLockRange ? pLockRange : pUnLockRange;

    if(!o || !range) return ERROR_INVALID_PARAMETER;

    if(!o->volume->driver->file_lock) return ERROR_NOT_SUPPORTED;

    return fsd_error(o->volume->driver->file_lock(o->file, (uint64_t)range->FileOffset, (uint64_t)range->RangeLength,
                                                  pLockRange != NULL));
}

// Searches.

static bool is_dots(const char *name) { return !base_strcmp(name, ".") || !base_strcmp(name, ".."); }

/** Whether an entry is one the search returns: its attributes allowed, its long or short name matching. */
static bool wanted(const fsd_search *s, const fs_entry *e)
{
    unsigned may  = s->attr & (FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_DIRECTORY);
    unsigned must = (unsigned)(s->attr >> 8) & 0x3F;

    if((e->attributes & (FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_DIRECTORY)) & ~may) return false;

    if((e->attributes & must) != must) return false;

    if(!(s->attr & FILE_NON83) && !is_dots(e->name) && e->short_name[0] && base_strcmp(e->name, e->short_name))
        return false;

    return !FSH_WILDMATCH((char *)s->pattern, (char *)e->name) ||
           (e->short_name[0] && !FSH_WILDMATCH((char *)s->pattern, (char *)e->short_name));
}

/** The directory's next entry, "." and ".." first where the disk keeps none. */
static fs_status next_entry(fsd_search *s, fs_entry *e, unsigned long long *position)
{
    if(!s->begun)
    {
        s->begun = true;

        if(!s->root)
        {
            fs_status status = s->volume->driver->dir_read(s->dir, &s->next);

            if(status != FS_OK && status != FS_END) return status;

            s->peeked = status == FS_OK;

            if(!s->peeked || base_strcmp(s->next.name, "."))
            {
                s->dots = DOT_SELF;
                s->made = true;
            }
        }
    }

    if(s->dots == DOT_SELF || s->dots == DOT_PARENT)
    {
        bool self = s->dots == DOT_SELF;

        *e = self ? s->directory : s->parent;
        base_strlcpy(e->name, self ? "." : "..", sizeof(e->name));
        e->short_name[0] = '\0';
        e->size          = 0;
        *position        = self ? POSITION_SELF : POSITION_PARENT;
        s->dots          = self ? DOT_PARENT : DOT_NONE;
        return FS_OK;
    }

    fs_status status;

    if(s->peeked)
    {
        *e        = s->next;
        s->peeked = false;
        status    = FS_OK;
    }
    else
        status = s->volume->driver->dir_read(s->dir, e);

    // Where the adapter made them, the disk's are not given again.
    while(status == FS_OK && s->made && is_dots(e->name)) status = s->volume->driver->dir_read(s->dir, e);

    if(status == FS_OK) *position = e->position;

    return status;
}

/** Writes one record at @p level; false when it does not fit. */
static bool record_out(const fs_entry *e, unsigned long long position, char **at, unsigned short *left,
                       unsigned short flags)
{
    size_t name   = base_strnlen(e->name, CCHMAXNAME_DOS64);
    size_t needed = FINDBUF_DOS64_SIZE(name) + ((flags & FF_GETPOS) ? sizeof(position) : 0);

    if(needed > *left) return false;

    if(flags & FF_GETPOS)
    {
        base_memcpy(*at, &position, sizeof(position));
        *at += sizeof(position);
    }

    FINDBUF_DOS64 *record = (FINDBUF_DOS64 *)(void *)*at;

    status_out(e, &record->fs);
    record->cbName = (unsigned short)name;
    base_memcpy(record->szName, e->name, name);
    record->szName[name] = '\0';
    *at += FINDBUF_DOS64_SIZE(name);
    *left = (unsigned short)(*left - needed);
    return true;
}

/** Fills @p pData with up to @p *pcMatch matching records. */
static int find_some(fsd_search *s, char *pData, unsigned short cbData, unsigned short *pcMatch, unsigned short level,
                     unsigned short flags)
{
    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    unsigned short wanted_count = *pcMatch ? *pcMatch : 1, found = 0, left = cbData;
    char          *at     = pData;
    fs_entry      *e      = dos64k_alloc(sizeof(*e));
    fs_status      status = FS_OK;

    if(!e) return ERROR_NOT_ENOUGH_MEMORY;

    while(found < wanted_count)
    {
        unsigned long long position = 0;

        if((status = next_entry(s, e, &position)) != FS_OK) break;

        if(!wanted(s, e)) continue;

        if(!record_out(e, position, &at, &left, flags))
        {
            // It is kept for the next call, which gives it first.
            s->next   = *e;
            s->peeked = true;

            if(!found)
            {
                dos64k_free(e);
                return ERROR_BUFFER_OVERFLOW;
            }

            break;
        }

        found++;
    }

    dos64k_free(e);
    *pcMatch = found;

    if(found) return 0;

    return status == FS_OK || status == FS_END ? ERROR_NO_MORE_FILES : fsd_error(status);
}

static int search_open(fsd_search *s)
{
    s->begun  = false;
    s->made   = false;
    s->peeked = false;
    s->dots   = DOT_NONE;
    return fsd_error(s->volume->driver->dir_open(s->volume, &s->directory, &s->dir));
}

int fsd_findfirst(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                  unsigned short attr, struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                  unsigned short *pcMatch, unsigned short level, unsigned short flags)
{
    (void)pcdfsd, (void)iCurDirEnd;

    fs_volume *v = volume_of(pcdfsi->cdi_hVPB);

    *search_of(pfsfsd) = NULL;

    if(!v) return ERROR_INVALID_DRIVE;

    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    fsd_search *s = dos64k_alloc(sizeof(*s));

    if(!s) return ERROR_NOT_ENOUGH_MEMORY;

    const char *last;
    char        dir[FS_PATH_MAX];
    int         error = ERROR_PATH_NOT_FOUND;

    s->volume = v;
    s->attr   = attr;

    if((last = split(pName, pcdfsi, dir, sizeof(dir))) && base_strlen(last) < sizeof(s->pattern))
    {
        base_strlcpy(s->pattern, last, sizeof(s->pattern));
        s->root = !base_strcmp(dir, "\\");
        error   = walk(v, NULL, dir, &s->directory);

        if(!error && !(s->directory.attributes & FS_ATTR_DIRECTORY)) error = ERROR_PATH_NOT_FOUND;

        if(error == ERROR_FILE_NOT_FOUND) error = ERROR_PATH_NOT_FOUND;
    }

    // ".." takes its parent's entry, as a directory's own ".." would show it; the root, which has no entry and no
    // times, the directory's own.
    if(!error && !s->root)
    {
        char        parent[FS_PATH_MAX];
        const char *dir_name = split(dir, NULL, parent, sizeof(parent));

        if(!dir_name || !base_strcmp(parent, "\\") || fs_walk(v, parent, &s->parent) != FS_OK) s->parent = s->directory;
    }

    if(!error) error = search_open(s);

    if(error)
    {
        dos64k_free(s);
        return error;
    }

    pfsfsi->fsi_hVPB   = pcdfsi->cdi_hVPB;
    *search_of(pfsfsd) = s;

    return find_some(s, pData, cbData, pcMatch, level, flags);
}

int fsd_findnext(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                 unsigned short *pcMatch, unsigned short level, unsigned short flags)
{
    (void)pfsfsi;

    fsd_search *s = *search_of(pfsfsd);

    return s ? find_some(s, pData, cbData, pcMatch, level, flags) : ERROR_INVALID_HANDLE;
}

int fsd_findfromname(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                     unsigned short *pcMatch, unsigned short level, unsigned long long position, char *pName,
                     unsigned short flags)
{
    (void)pfsfsi;

    fsd_search *s = *search_of(pfsfsd);

    if(!s) return ERROR_INVALID_HANDLE;

    // From the start again, to the entry at the position, or of the name where the positions do not tell.
    s->volume->driver->dir_close(s->dir);

    int error = search_open(s);

    if(error) return error;

    fs_entry *e = dos64k_alloc(sizeof(*e));

    if(!e) return ERROR_NOT_ENOUGH_MEMORY;

    unsigned long long at;
    fs_status          status;

    (void)pName;

    while((status = next_entry(s, e, &at)) == FS_OK)
        if(at == position) break;

    dos64k_free(e);

    if(status != FS_OK)
    {
        *pcMatch = 0;
        return status == FS_END ? ERROR_NO_MORE_FILES : fsd_error(status);
    }

    return find_some(s, pData, cbData, pcMatch, level, flags);
}

int fsd_findclose(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd)
{
    (void)pfsfsi;

    fsd_search *s = *search_of(pfsfsd);

    if(!s) return 0;

    s->volume->driver->dir_close(s->dir);
    dos64k_free(s);
    *search_of(pfsfsd) = NULL;
    return 0;
}

int fsd_flushbuf(unsigned short hVPB, unsigned short flag)
{
    (void)flag;

    fs_volume *v = volume_of(hVPB);

    if(!v) return ERROR_INVALID_DRIVE;

    return v->driver->flush ? fsd_error(v->driver->flush(v)) : 0;
}

int fsd_fsctl(union argdat *pArgDat, unsigned short iArgType, unsigned short func, char *pParm, unsigned long lenParm,
              unsigned long *plenParmIO, char *pData, unsigned long lenData, unsigned long *plenDataIO)
{
    (void)plenParmIO;

    switch(func)
    {
        case FSCTL_FUNC_EASIZE:
        {
            unsigned short sizes[2] = {0, 0};

            if(lenData < sizeof(sizes)) return ERROR_BUFFER_OVERFLOW;

            base_memcpy(pData, sizes, sizeof(sizes));

            if(plenDataIO) *plenDataIO = sizeof(sizes);

            return 0;
        }
        case FSCTL_FUNC_CODEPAGE:
        {
            const nls_codepage *codepage = NULL;
            unsigned short      number;

            if(lenParm < sizeof(number)) return ERROR_INVALID_PARAMETER;

            base_memcpy(&number, pParm, sizeof(number));

            if(!(codepage = nls_codepage_find(number))) codepage = nls_codepage_find(437);

            for(fsd_volume *v = volumes; v; v = v->next) fs_set_codepage(v->volume, codepage);

            return 0;
        }
        case FSCTL_FUNC_RECODE:
        {
            unsigned short number;

            if(iArgType != FSCTL_ARG_CURNAME || lenParm < sizeof(number) || !pData || !lenData)
                return ERROR_INVALID_PARAMETER;

            base_memcpy(&number, pParm, sizeof(number));

            fs_volume          *v    = volume_of(pArgDat->cd.pcdfsi->cdi_hVPB);
            const nls_codepage *from = nls_codepage_find(number);
            char                out[FS_PATH_MAX];

            if(!v) return ERROR_INVALID_DRIVE;

            fs_status status = fs_walk_recode(v, from ? from : nls_codepage_find(437),
                                              on_volume(pData, pArgDat->cd.pcdfsi), out, sizeof(out));

            if(status != FS_OK) return fsd_error(status);

            if(base_strlen(out) >= lenData) return ERROR_BUFFER_OVERFLOW;

            base_strlcpy(pData, out, lenData);

            if(plenDataIO) *plenDataIO = (unsigned long)base_strlen(out) + 1;

            return 0;
        }
        case FSCTL_FUNC_DRDOS_PASSWORD:
        {
            FSCTL_DRDOS_PASSWORD password;

            if(iArgType != FSCTL_ARG_CURNAME || lenParm < sizeof(password)) return ERROR_INVALID_PARAMETER;

            base_memcpy(&password, pParm, sizeof(password));

            fs_volume *v = volume_of(pArgDat->cd.pcdfsi->cdi_hVPB);
            fs_entry   entry;

            if(!v) return ERROR_INVALID_DRIVE;

            if(!v->driver->set_drdos_password) return ERROR_NOT_SUPPORTED;

            // The root asks whether the volume can keep them.
            if(!base_strcmp(on_volume(pArgDat->cd.pPath, pArgDat->cd.pcdfsi), "\\"))
                return fsd_error(v->driver->set_drdos_password(v, NULL, 0, 0));

            int error = walk(v, pArgDat->cd.pcdfsi, pArgDat->cd.pPath, &entry);

            return error ? error
                         : fsd_error(v->driver->set_drdos_password(v, &entry, password.usHash, password.usRights));
        }
        default:
            return ERROR_NOT_SUPPORTED;
    }
}

int fsd_fsinfo(unsigned short flag, unsigned short hVPB, char *pData, unsigned short cbData, unsigned short level)
{
    fs_volume *v = volume_of(hVPB);

    if(!v) return ERROR_INVALID_DRIVE;

    if(level != FSIL_DOS64) return ERROR_NOT_SUPPORTED;

    if(cbData < sizeof(FSINFO_DOS64)) return ERROR_BUFFER_OVERFLOW;

    FSINFO_DOS64 out;

    if(flag == INFO_SET)
    {
        base_memcpy(&out, pData, sizeof(out));
        out.szLabel[sizeof(out.szLabel) - 1] = '\0';

        return v->driver->set_label ? fsd_error(v->driver->set_label(v, out.szLabel)) : ERROR_WRITE_PROTECT;
    }

    if(flag != INFO_RETRIEVE) return ERROR_INVALID_FUNCTION;

    fs_volume_info info;

    base_memset(&info, 0, sizeof(info));

    fs_status status = v->driver->info(v, &info);

    if(status != FS_OK) return fsd_error(status);

    base_memset(&out, 0, sizeof(out));
    base_strlcpy(out.szFileSystem, info.type, sizeof(out.szFileSystem));
    base_strlcpy(out.szLabel, info.label, sizeof(out.szLabel));
    out.ulSerial       = info.serial;
    out.cbSector       = v->device.sector_size;
    out.cbCluster      = info.cluster_size;
    out.cClusters      = info.clusters;
    out.cClustersAvail = info.free_clusters;
    base_memcpy(pData, &out, sizeof(out));
    return 0;
}

int fsd_init(char *szParm, const dos64_driver_info *pInfo, void *pMiniFSD, unsigned short usInstance)
{
    (void)pInfo, (void)pMiniFSD, (void)usInstance;

    // It takes no parameters, and refuses one, saying nothing, as the kernel tells the user (D279).
    for(const char *p = szParm; p && *p; p++)
        if(*p != ' ' && *p != '\t') return ERROR_INVALID_PARAMETER;

    return 0;
}

int fsd_ioctl(struct sffsi *psffsi, struct sffsd *psffsd, unsigned short cat, unsigned short func, char *pParm,
              unsigned long lenMaxParm, unsigned long *plenInOutParm, char *pData, unsigned long lenMaxData,
              unsigned long *plenInOutData)
{
    (void)psffsi, (void)plenInOutParm;

    fsd_open *o = *open_of(psffsd);

    if(!o) return ERROR_INVALID_HANDLE;

    // The runs of the file's sectors: the first run asked for in pParm, the runs to pData.
    if(cat != IOCTL_CAT_DOS64 || func != 0x20) return ERROR_NOT_SUPPORTED;

    if(!o->volume->driver->file_extents) return ERROR_NOT_SUPPORTED;

    unsigned long long first;

    if(lenMaxParm < sizeof(first)) return ERROR_INVALID_PARAMETER;

    base_memcpy(&first, pParm, sizeof(first));

    size_t    count  = 0;
    fs_status status = o->volume->driver->file_extents(o->file, (size_t)first, (fs_extent *)(void *)pData,
                                                       lenMaxData / sizeof(fs_extent), &count);

    if(plenInOutData) *plenInOutData = (unsigned long)(count * sizeof(fs_extent));

    return fsd_error(status);
}

int fsd_mkdir(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd, char *pEABuf,
              unsigned short flags)
{
    (void)pcdfsd, (void)iCurDirEnd, (void)pEABuf, (void)flags;

    fs_volume  *v = volume_of(pcdfsi->cdi_hVPB);
    fs_entry    dir, made;
    const char *last;

    if(!v) return ERROR_INVALID_DRIVE;

    int error = walk_parent(v, pcdfsi, pName, &dir, &last);

    if(error) return error;

    if(!v->driver->create) return ERROR_WRITE_PROTECT;

    return fsd_error(v->driver->create(v, &dir, last, FS_ATTR_DIRECTORY, &made));
}

int fsd_move(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc, unsigned short iSrcCurDirEnd, char *pDst,
             unsigned short iDstCurDirEnd, unsigned short flags)
{
    (void)pcdfsd, (void)iSrcCurDirEnd, (void)iDstCurDirEnd, (void)flags;

    fs_volume  *v = volume_of(pcdfsi->cdi_hVPB);
    fs_entry   *entries;
    const char *last;

    if(!v) return ERROR_INVALID_DRIVE;

    if(!(entries = dos64k_alloc(3 * sizeof(fs_entry)))) return ERROR_NOT_ENOUGH_MEMORY;

    int error = walk(v, pcdfsi, pSrc, &entries[0]);

    if(!error) error = walk_parent(v, pcdfsi, pDst, &entries[1], &last);

    if(!error && !v->driver->rename) error = ERROR_WRITE_PROTECT;

    if(!error) error = fsd_error(v->driver->rename(v, &entries[0], &entries[1], last, &entries[2]));

    dos64k_free(entries);
    return error;
}

int fsd_newsizel(struct sffsi *psffsi, struct sffsd *psffsd, unsigned long long len, unsigned short IOflag)
{
    (void)IOflag;

    fsd_open *o = *open_of(psffsd);

    if(!o) return ERROR_INVALID_HANDLE;

    if(!o->volume->driver->file_truncate) return ERROR_WRITE_PROTECT;

    fs_status status = o->volume->driver->file_truncate(o->file, len);

    if(status == FS_OK) psffsi->sfi_sizel = (long long)len;

    return fsd_error(status);
}

/** Opens an entry, telling a file system others share, as a server's, the access and the sharing the mode asks. */
static fs_status open_entry(fs_volume *v, const fs_entry *entry, unsigned long mode, fs_file **file)
{
    const fs_driver *d = v->driver;

    if(!d->file_open_shared) return d->file_open(v, entry, file);

    unsigned long access  = mode & DOS64_OPEN_ACCESS;
    unsigned      wants   = access == DOS64_OPEN_READ || access == OPEN_ACCESS_EXECUTE ? FS_OPEN_READ
                            : access == DOS64_OPEN_WRITE ? FS_OPEN_WRITE
                                                         : (unsigned)(FS_OPEN_READ | FS_OPEN_WRITE);
    unsigned      sharing = 0;

    // Compatibility mode, which other computers do not know, shares as deny none does, as Windows' OpenFile has it.
    switch(mode & DOS64_OPEN_SHARE)
    {
        case DOS64_OPEN_SHARE_DENY_ALL:
            break;
        case DOS64_OPEN_SHARE_DENY_WRITE:
            sharing = FS_SHARE_READ;
            break;
        case DOS64_OPEN_SHARE_DENY_READ:
            sharing = FS_SHARE_WRITE;
            break;
        default:
            sharing = FS_SHARE_READ | FS_SHARE_WRITE;
            break;
    }

    return d->file_open_shared(v, entry, wants, sharing, file);
}

int fsd_opencreate(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                   struct sffsi *psffsi, struct sffsd *psffsd, unsigned long ulOpenMode, unsigned short usOpenFlag,
                   unsigned short *pusAction, unsigned short usAttr, char *pcEABuf, unsigned short *pfgenflag)
{
    (void)pcdfsd, (void)iCurDirEnd, (void)pcEABuf;

    fs_volume *v = volume_of(pcdfsi->cdi_hVPB);
    fsd_open  *o;

    if(pfgenflag) *pfgenflag = 0;

    *open_of(psffsd) = NULL;

    if(!v) return ERROR_INVALID_DRIVE;

    if(!(o = dos64k_alloc(sizeof(*o)))) return ERROR_NOT_ENOUGH_MEMORY;

    unsigned short action  = FILE_EXISTED;
    bool           writing = (ulOpenMode & DOS64_OPEN_ACCESS) == DOS64_OPEN_WRITE ||
                             (ulOpenMode & DOS64_OPEN_ACCESS) == DOS64_OPEN_READ_WRITE;
    int            error   = walk(v, pcdfsi, pName, &o->entry);

    if(!error)
    {
        if(o->entry.attributes & FS_ATTR_DIRECTORY)
            error = ERROR_ACCESS_DENIED;
        else if((usOpenFlag & 0x0F) == OPEN_ACTION_FAIL_IF_EXISTS)
            error = ERROR_FILE_EXISTS;
        else if(writing && (o->entry.attributes & FS_ATTR_READ_ONLY))
            error = ERROR_ACCESS_DENIED;
#ifndef FSD_MINI
        else if((usOpenFlag & 0x0F) == OPEN_ACTION_REPLACE_IF_EXISTS)
            action = FILE_TRUNCATED;
#endif
    }
#ifndef FSD_MINI
    // A mini driver creates and truncates nothing: it opens existing files to read them.
    else if(error == ERROR_FILE_NOT_FOUND && (usOpenFlag & 0xF0) == OPEN_ACTION_CREATE_IF_NEW)
    {
        fs_entry    dir;
        const char *last;

        error = walk_parent(v, pcdfsi, pName, &dir, &last);

        if(!error && !v->driver->create) error = ERROR_WRITE_PROTECT;

        if(!error)
            error = fsd_error(v->driver->create(
                v, &dir, last, (uint8_t)(usAttr & (FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN | FS_ATTR_SYSTEM)), &o->entry));

        action = FILE_CREATED;
    }
#else
    (void)usAttr;
#endif

    if(!error && writing && !v->driver->file_write) error = ERROR_ACCESS_DENIED;

    if(!error) error = fsd_error(open_entry(v, &o->entry, ulOpenMode, &o->file));

#ifndef FSD_MINI
    if(!error && action == FILE_TRUNCATED)
    {
        error = v->driver->file_truncate ? fsd_error(v->driver->file_truncate(o->file, 0)) : ERROR_WRITE_PROTECT;

        if(error)
            v->driver->file_close(o->file);
        else
            o->entry.size = 0;
    }
#endif

    if(error)
    {
        dos64k_free(o);
        return error;
    }

    o->volume             = v;
    psffsi->sfi_sizel     = (long long)o->entry.size;
    psffsi->sfi_positionl = 0;
    psffsi->sfi_ctime     = time_out(&o->entry.created);
    psffsi->sfi_atime     = time_out(&o->entry.accessed);
    psffsi->sfi_mtime     = time_out(&o->entry.modified);
    psffsi->sfi_DOSattr   = o->entry.attributes;
    psffsi->sfi_fileid    = file_id(&o->entry);
    psffsi->sfi_type      = STYPE_FILE;
    *open_of(psffsd)      = o;

    if(pusAction) *pusAction = action;

    return 0;
}

int fsd_pathinfo(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                 unsigned short iCurDirEnd, unsigned short level, char *pData, unsigned short cbData)
{
    (void)pcdfsd, (void)iCurDirEnd;

    fs_volume *v = volume_of(pcdfsi->cdi_hVPB);
    fs_entry  *entry;

    if(!v) return ERROR_INVALID_DRIVE;

    if(level != FIL_DOS64 && level != FIL_CASEPRESERVED) return ERROR_NOT_SUPPORTED;

    if(!(entry = dos64k_alloc(sizeof(*entry)))) return ERROR_NOT_ENOUGH_MEMORY;

    int error = 0;

    if(level == FIL_CASEPRESERVED)
    {
        char named[FS_PATH_MAX];

        if(flag != PI_RETRIEVE)
            error = ERROR_INVALID_FUNCTION;
        else
            error = fsd_error(fs_walk_named(v, on_volume(pName, pcdfsi), entry, named, sizeof(named)));

        // The drive's letter, or a UNC name's share, then the path as the disk names it.
        size_t root = root_length(pName, pcdfsi);

        if(!error && base_strlen(named) + root + 1 > cbData) error = ERROR_BUFFER_OVERFLOW;

        if(!error)
        {
            base_memcpy(pData, pName, root);
            base_strlcpy(pData + root, named, (size_t)cbData - root);
        }
    }
    else if(cbData < sizeof(FILESTATUS_DOS64))
        error = ERROR_BUFFER_OVERFLOW;
    else if(!(error = walk(v, pcdfsi, pName, entry)))
    {
        FILESTATUS_DOS64 fs;

        if(flag == PI_RETRIEVE)
        {
            status_out(entry, &fs);
            base_memcpy(pData, &fs, sizeof(fs));
        }
        else if(flag == PI_SET)
        {
            base_memcpy(&fs, pData, sizeof(fs));
            error = set_status(v, entry, &fs);
        }
        else
            error = ERROR_INVALID_FUNCTION;
    }

    dos64k_free(entry);
    return error;
}

int fsd_processname(char *pNameBuf)
{
    (void)pNameBuf;

    return 0;
}

int fsd_read(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen, unsigned short IOflag)
{
    (void)IOflag;

    fsd_open *o = *open_of(psffsd);

    if(!o) return ERROR_INVALID_HANDLE;

    size_t    done   = 0;
    fs_status status = o->volume->driver->file_read(o->file, (uint64_t)psffsi->sfi_positionl, pData, *pLen, &done);

    psffsi->sfi_positionl += (long long)done;
    *pLen = (unsigned long)done;
    return fsd_error(status);
}

int fsd_rmdir(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd)
{
    (void)pcdfsd, (void)iCurDirEnd;

    fs_volume *v = volume_of(pcdfsi->cdi_hVPB);
    fs_entry   entry;

    if(!v) return ERROR_INVALID_DRIVE;

    int error = walk(v, pcdfsi, pName, &entry);

    if(error) return error == ERROR_FILE_NOT_FOUND ? ERROR_PATH_NOT_FOUND : error;

    if(!(entry.attributes & FS_ATTR_DIRECTORY)) return ERROR_PATH_NOT_FOUND;

    return v->driver->remove ? fsd_error(v->driver->remove(v, &entry)) : ERROR_WRITE_PROTECT;
}

int fsd_shutdown(unsigned short type, unsigned long reserved)
{
    (void)type, (void)reserved;

    return 0;
}

int fsd_verifyuncname(unsigned short flag, char *pName)
{
    (void)flag, (void)pName;

    return ERROR_NOT_SUPPORTED;
}

int fsd_write(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen, unsigned short IOflag)
{
    (void)IOflag;

    fsd_open *o = *open_of(psffsd);

    if(!o) return ERROR_INVALID_HANDLE;

    if(!o->volume->driver->file_write) return ERROR_WRITE_PROTECT;

    size_t    done   = 0;
    fs_status status = o->volume->driver->file_write(o->file, (uint64_t)psffsi->sfi_positionl, pData, *pLen, &done);

    psffsi->sfi_positionl += (long long)done;

    if(psffsi->sfi_positionl > psffsi->sfi_sizel) psffsi->sfi_sizel = psffsi->sfi_positionl;

    *pLen = (unsigned long)done;
    return fsd_error(status);
}