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
 * @file udfifs.c
 * @brief UDF.IFS: UDF volumes, read-only, on DOS64's installable file system interface (D392, D396).
 *
 * A local file system driver over the UDF reader (udf.h): FS_MOUNT takes the volumes whose Volume Recognition
 * Sequence names UDF, on CDs, DVDs and Blu-ray discs and on hard disks and USB drives, at any logical block size of 512
 * to 4096 bytes; files are read, directories searched, and every call that would change the volume answers
 * ERROR_WRITE_PROTECT. Each file has its long name, as recorded, and the MS-DOS name UDF defines for it, which the
 * reader makes; the times recorded with their offset from UTC are given in the zone's local time.
 *
 * The reader keeps nothing in memory between calls, so each volume keeps the entries of the last paths it found, which
 * the walks of later names start from. The kernel runs one file system call at a time and never enters a driver while
 * one of its calls waits (D156), so a volume's scratch entries and its cache need no lock.
 */

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#include <dos64/ifs.h>

#include "udf.h"
#include "udfenv.h"

#define CACHE_ENTRIES 16  ///< The paths each volume remembers.

#define DOT_NONE   0  ///< The directory's entries come next.
#define DOT_SELF   1  ///< "." comes next.
#define DOT_PARENT 2  ///< ".." comes next.

#define POSITION_SELF   0xFFFFFFFFFFFFFFFEull  ///< The position of ".".
#define POSITION_PARENT 0xFFFFFFFFFFFFFFFDull  ///< The position of "..".

DOS64_FSD_EXPORT char          FS_NAME[]    = "UDF";
DOS64_FSD_EXPORT unsigned long FS_ATTRIBUTE = FSA_LARGEFILE | FSA_LVL7 | FSA_VERSION(DOS64_IFS_VERSION);

/** A path the volume found, and its entry. */
typedef struct
{
    uint32_t   used;  ///< When it was last used, from the volume's clock; 0 for a free slot.
    char       path[CCHMAXPATH];
    udfr_entry entry;
} cached;

/** A volume mounted: in its VPB's vpfsd, a pointer to this. */
typedef struct
{
    udfr_volume   *reader;
    udfr_device    device;
    unsigned short hvpb;
    bool           mounting;  ///< FS_MOUNT reads: errors are returned, never put to the program as critical ones.
    uint32_t       clock;
    udfr_entry     root;
    udfr_entry     scratch;  ///< The entry a walk finds before it is cached.
    cached         cache[CACHE_ENTRIES];
    char           path[CCHMAXPATH];  ///< The path a walk builds.
} volume;

/** An open file: in its sffsd, a pointer to this. */
typedef struct
{
    volume    *v;
    udfr_file *file;
    udfr_entry entry;
} open_file;

/** A search: in its fsfsd, a pointer to this. */
typedef struct
{
    volume            *v;
    udfr_dir          *dir;
    udfr_entry         directory;
    udfr_entry         parent;  ///< The directory's parent, for "..".
    bool               root;
    int                dots;    ///< DOT_*.
    bool               peeked;  ///< @c next holds an entry that did not fit in the last call's buffer.
    udfr_entry         next;
    unsigned long long next_position;
    unsigned short     attr;
    char               pattern[CCHMAXPATH];
} search;

// Memory and text, without the C library.

void *udf_env_allocate(size_t size)
{
    // Each block remembers its size, which reallocation needs, in 16 bytes that keep it aligned as the kernel's.
    uint64_t *block = size <= SIZE_MAX - 16 ? dos64k_alloc(size + 16) : NULL;

    if(!block) return NULL;

    block[0] = size;
    return block + 2;
}

void *udf_env_reallocate(void *block, size_t size)
{
    if(!block) return udf_env_allocate(size);

    size_t had   = (size_t)((uint64_t *)block)[-2];
    void  *grown = udf_env_allocate(size);

    if(!grown) return NULL;

    memcpy(grown, block, had < size ? had : size);
    udf_env_free(block);
    return grown;
}

void udf_env_free(void *block)
{
    if(block) dos64k_free((uint64_t *)block - 2);
}

static size_t length_of(const char *s)
{
    size_t n = 0;

    while(s[n]) n++;

    return n;
}

/** Copies a string into @p size bytes, cut short if needed. */
static void copy_string(char *to, const char *from, size_t size)
{
    size_t n = 0;

    for(; n + 1 < size && from[n]; n++) to[n] = from[n];

    to[n] = '\0';
}

static bool same_string(const char *a, const char *b)
{
    while(*a && *a == *b) a++, b++;

    return *a == *b;
}

static bool is_dots(const char *name) { return same_string(name, ".") || same_string(name, ".."); }

// Errors, times and entries.

static int error_of(udfr_status status)
{
    switch(status)
    {
        case UDFR_OK:
            return 0;
        case UDFR_END:
            return ERROR_NO_MORE_FILES;
        case UDFR_NOT_FOUND:
            return ERROR_FILE_NOT_FOUND;
        case UDFR_NOT_DIRECTORY:
            return ERROR_PATH_NOT_FOUND;
        case UDFR_IS_DIRECTORY:
        case UDFR_UNSUPPORTED:  // A symbolic link, which the reader lists but does not follow.
            return ERROR_ACCESS_DENIED;
        case UDFR_NO_MEMORY:
            return ERROR_NOT_ENOUGH_MEMORY;
        case UDFR_INVALID:
            return ERROR_INVALID_PARAMETER;
        case UDFR_NOT_UDF:
            return ERROR_VOLUME_NOT_MOUNTED;
        case UDFR_CORRUPT:
        case UDFR_IO_ERROR:
        default:
            return ERROR_GEN_FAILURE;
    }
}

/** Days from 1970-01-01 to a date of the proleptic Gregorian calendar. */
static int64_t days_from_civil(int64_t year, unsigned month, unsigned day)
{
    year -= month <= 2;

    int64_t  era = (year >= 0 ? year : year - 399) / 400;
    unsigned yoe = (unsigned)(year - era * 400);
    unsigned doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

    return era * 146097 + (int64_t)doe - 719468;
}

/** The date of a count of days from 1970-01-01. */
static void civil_from_days(int64_t days, int64_t *year, unsigned *month, unsigned *day)
{
    days += 719468;

    int64_t  era = (days >= 0 ? days : days - 146096) / 146097;
    unsigned doe = (unsigned)(days - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp  = (5 * doy + 2) / 153;

    *day   = doy - (153 * mp + 2) / 5 + 1;
    *month = mp < 10 ? mp + 3 : mp - 9;
    *year  = (int64_t)yoe + era * 400 + (*month <= 2);
}

/**
 * A time as recorded, in the writer's local time with its offset from UTC, in the zone's local time; one recorded
 * without an offset is taken as local already, as is one that is not a valid date.
 */
static dos64_time local_time(const udfr_time *t)
{
    dos64_time out = {t->year, t->month, t->day, t->hour, t->minute, t->second, t->hundredths};

    if(!t->year || t->offset == UDFR_NO_OFFSET || t->month < 1 || t->month > 12 || t->day < 1 || t->day > 31 ||
       t->hour > 23 || t->minute > 59 || t->second > 59)
        return out;

    int64_t  utc   = days_from_civil(t->year, t->month, t->day) * 86400 + t->hour * 3600 + t->minute * 60 + t->second -
                     (int64_t)t->offset * 60;
    int64_t  local = dos64k_local_time(utc);
    int64_t  days = (local >= 0 ? local : local - 86399) / 86400, seconds = local - days * 86400, year;
    unsigned month, day;

    civil_from_days(days, &year, &month, &day);

    if(year < 1 || year > 65535) return out;

    out.year   = (uint16_t)year;
    out.month  = (uint8_t)month;
    out.day    = (uint8_t)day;
    out.hour   = (uint8_t)(seconds / 3600);
    out.minute = (uint8_t)(seconds / 60 % 60);
    out.second = (uint8_t)(seconds % 60);
    return out;
}

static void status_of(const volume *v, const udfr_entry *e, bool named, FILESTATUS_DOS64 *fs)
{
    uint32_t block = udfr_block_size(v->reader);

    memset(fs, 0, sizeof(*fs));
    fs->ftCreation   = local_time(&e->created);
    fs->ftLastAccess = local_time(&e->accessed);
    fs->ftLastWrite  = local_time(&e->modified);
    fs->cbFile       = e->attributes & UDFR_ATTR_DIRECTORY ? 0 : e->size;
    fs->cbFileAlloc  = (fs->cbFile + block - 1) / block * block;
    fs->ullFileId    = e->id;
    fs->attrFile     = e->attributes;

    if(named) copy_string(fs->szShortName, e->dos_name, sizeof(fs->szShortName));
}

// The volume's device: its VPB's sectors.

static bool device_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    volume        *v       = context;
    unsigned long  done    = count;
    unsigned short allowed = v->mounting ? DVIO_ALLOWFAIL : DVIO_ALLOWFAIL | DVIO_ALLOWRETRY;

    return !FSH_DOVOLIO(v->mounting ? DVIO_OPREAD | DVIO_OPHARDERR : DVIO_OPREAD, allowed, v->hvpb, buffer, &done,
                        sector) &&
           done == count;
}

static int device_log(void *context, const char *format, ...)
{
    (void)context;

    char    line[160];
    va_list arguments;

    va_start(arguments, format);
    dos64k_vformat(line, sizeof(line), format, arguments);
    va_end(arguments);

    size_t n = length_of(line);

    if(n && line[n - 1] == '\n') line[n - 1] = '\0';

    dos64k_log("UDF.IFS: %s", line);
    return (int)n;
}

/**
 * Whether the Volume Recognition Sequence names UDF: an NSR descriptor after a BEA01 one, from byte 32768, every 2048
 * bytes or every sector where sectors are larger (UDF 2.60 2.1.7). A volume that does not is refused with one read.
 */
static bool recognized(unsigned short hvpb, const struct vpfsi *fsi)
{
    uint32_t      step  = fsi->vpi_bsize > 2048 ? (uint32_t)fsi->vpi_bsize : 2048;
    unsigned long count = (unsigned long)(16 * step / fsi->vpi_bsize);
    uint64_t      first = 32768 / fsi->vpi_bsize;
    bool          found = false;
    uint8_t      *buffer;

    if(!fsi->vpi_bsize || fsi->vpi_bsize > 4096 || (fsi->vpi_totsec && first + count > fsi->vpi_totsec)) return false;

    if(!(buffer = dos64k_alloc(count * fsi->vpi_bsize))) return false;

    if(!FSH_DOVOLIO(DVIO_OPREAD | DVIO_OPHARDERR, DVIO_ALLOWFAIL, hvpb, buffer, &count, first) &&
       count == 16 * step / fsi->vpi_bsize)
    {
        bool extended = false;

        for(uint32_t i = 0; i < 16 && !found; i++)
        {
            const uint8_t *d = buffer + i * step;

            if(!memcmp(d + 1, "BEA01", 5))
                extended = true;
            else if(extended && (!memcmp(d + 1, "NSR02", 5) || !memcmp(d + 1, "NSR03", 5)))
                found = true;
            else if(!memcmp(d + 1, "TEA01", 5))
                extended = false;
        }
    }

    dos64k_free(buffer);
    return found;
}

static volume **work_of(struct vpfsd *pvpfsd) { return (volume **)(void *)pvpfsd->vpi_work; }

/** The volume of a VPB, or NULL. */
static volume *volume_of(unsigned short hvpb)
{
    struct vpfsi *fsi;
    struct vpfsd *fsd;

    if(FSH_GETVOLPARM(hvpb, &fsi, &fsd)) return NULL;

    return *work_of(fsd);
}

static open_file **open_of(struct sffsd *psffsd) { return (open_file **)(void *)psffsd->sfd_work; }

static search **search_of(struct fsfsd *pfsfsd) { return (search **)(void *)pfsfsd->fsd_work; }

// Paths.

/** The part of a canonical name the volume walks: "\DIR\FILE" of "C:\DIR\FILE", "" for the root. */
static const char *on_volume(const char *name)
{
    if(name[0] && name[1] == ':') name += 2;

    while(*name == '\\') name++;

    return name;
}

static const udfr_entry *cache_find(volume *v, const char *path, size_t length)
{
    for(int i = 0; i < CACHE_ENTRIES; i++)
    {
        cached *c = &v->cache[i];

        if(c->used && !memcmp(c->path, path, length) && !c->path[length])
        {
            c->used = ++v->clock;
            return &c->entry;
        }
    }

    return NULL;
}

static void cache_keep(volume *v, const char *path, size_t length, const udfr_entry *entry)
{
    if(length >= CCHMAXPATH) return;

    cached *slot = &v->cache[0];

    for(int i = 1; i < CACHE_ENTRIES && slot->used; i++)
        if(v->cache[i].used < slot->used) slot = &v->cache[i];

    memcpy(slot->path, path, length);
    slot->path[length] = '\0';
    slot->entry        = *entry;
    slot->used         = ++v->clock;
}

static void cache_clear(volume *v)
{
    for(int i = 0; i < CACHE_ENTRIES; i++) v->cache[i].used = 0;
}

/**
 * Finds the entry of a path below the root, its names separated by backslashes: from the longest of its leading
 * paths the volume remembers, each name after it looked up and remembered. A directory missing on the way is
 * ERROR_FILE_NOT_FOUND, as DOS64's other file systems answer, a file on the way ERROR_PATH_NOT_FOUND.
 */
static int walk(volume *v, const char *name, udfr_entry *entry)
{
    const char *path   = on_volume(name);
    size_t      length = length_of(path);

    while(length && path[length - 1] == '\\') length--;

    if(!length)
    {
        *entry = v->root;
        return 0;
    }

    // The longest leading path remembered, at a backslash.
    size_t            done  = length;
    const udfr_entry *found = NULL;

    while(done && !(found = cache_find(v, path, done)))
    {
        while(done && path[done - 1] != '\\') done--;

        while(done && path[done - 1] == '\\') done--;
    }

    *entry = found ? *found : v->root;

    while(done < length)
    {
        while(path[done] == '\\') done++;

        size_t start = done;

        while(done < length && path[done] != '\\') done++;

        size_t part = done - start;

        if(part >= sizeof(v->path)) return ERROR_INVALID_NAME;

        if(!(entry->attributes & UDFR_ATTR_DIRECTORY)) return ERROR_PATH_NOT_FOUND;

        memcpy(v->path, path + start, part);
        v->path[part] = '\0';

        udfr_status status = udfr_lookup(v->reader, entry, v->path, &v->scratch);

        if(status != UDFR_OK) return error_of(status);

        *entry = v->scratch;
        cache_keep(v, path, done, entry);
    }

    return 0;
}

/** Splits a canonical name into its directory, which @p dir gets, and its last name, which it returns; NULL for the
 * root. */
static const char *split(const char *name, char *dir, size_t size)
{
    const char *path = on_volume(name);
    size_t      last = length_of(path);

    if(!last) return NULL;

    while(last && path[last - 1] != '\\') last--;

    size_t length = last ? last - 1 : 0;

    if(length >= size) return NULL;

    memcpy(dir, path, length);
    dir[length] = '\0';
    return path + last;
}

// Mounting.

DOS64_FSD_EXPORT int FS_INIT(char *szParm, const dos64_driver_info *pInfo, void *pMiniFSD, unsigned short usInstance)
{
    (void)pInfo, (void)pMiniFSD;

    // A parameter is refused, the driver saying nothing, as the kernel tells the user (D279).
    for(const char *p = szParm; p && *p; p++)
        if(*p != ' ' && *p != '\t') return ERROR_INVALID_PARAMETER;

    dos64k_log("UDF.IFS: instance %u", usInstance);
    return 0;
}

DOS64_FSD_EXPORT int FS_MOUNT(unsigned short flag, struct vpfsi *pvpfsi, struct vpfsd *pvpfsd, unsigned short hVPB,
                              char *pBoot)
{
    (void)pBoot;

    volume *v = *work_of(pvpfsd);

    // A medium gone with files open: their reads fail at the device until it comes back, and nothing is to be written.
    if(flag == MOUNT_VOL_REMOVED) return 0;

    if(flag == MOUNT_RELEASE)
    {
        if(v)
        {
            udfr_unmount(v->reader);
            dos64k_free(v);
        }

        *work_of(pvpfsd) = NULL;
        return 0;
    }

    if(flag != MOUNT_MOUNT) return ERROR_NOT_SUPPORTED;

    if(!recognized(hVPB, pvpfsi)) return ERROR_VOLUME_NOT_MOUNTED;

    if(!(v = dos64k_alloc(sizeof(*v)))) return ERROR_NOT_ENOUGH_MEMORY;

    v->hvpb     = hVPB;
    v->mounting = true;
    v->device   = (udfr_device){.sector_size = (uint32_t)pvpfsi->vpi_bsize,
                                .sectors     = pvpfsi->vpi_totsec,
                                .read        = device_read,
                                .context     = v,
                                .log         = device_log};

    udfr_status status = udfr_mount(&v->device, &v->reader);

    if(status == UDFR_OK) status = udfr_root(v->reader, &v->root);

    v->mounting = false;

    if(status != UDFR_OK)
    {
        dos64k_log("UDF.IFS: a UDF volume that cannot be read (%d)", (int)status);
        udfr_unmount(v->reader);
        dos64k_free(v);
        return status == UDFR_NO_MEMORY ? ERROR_NOT_ENOUGH_MEMORY : ERROR_VOLUME_NOT_MOUNTED;
    }

    pvpfsi->vpi_vid = udfr_serial(v->reader);
    copy_string(pvpfsi->vpi_text, udfr_label(v->reader), sizeof(pvpfsi->vpi_text));
    *work_of(pvpfsd) = v;
    dos64k_log("UDF.IFS: UDF %x.%02x volume %s, blocks of %u bytes", udfr_revision(v->reader) >> 8,
               udfr_revision(v->reader) & 0xFF, udfr_label(v->reader), (unsigned)udfr_block_size(v->reader));
    return 0;
}

DOS64_FSD_EXPORT int FS_FSINFO(unsigned short flag, unsigned short hVPB, char *pData, unsigned short cbData,
                               unsigned short level)
{
    volume       *v = volume_of(hVPB);
    struct vpfsi *fsi;

    if(!v || FSH_GETVOLPARM(hVPB, &fsi, NULL)) return ERROR_INVALID_DRIVE;

    if(flag == INFO_SET) return ERROR_WRITE_PROTECT;

    if(flag != INFO_RETRIEVE) return ERROR_INVALID_FUNCTION;

    if(level != FSIL_DOS64) return ERROR_NOT_SUPPORTED;

    if(cbData < sizeof(FSINFO_DOS64)) return ERROR_BUFFER_OVERFLOW;

    FSINFO_DOS64 info;
    uint32_t     block = udfr_block_size(v->reader);

    memset(&info, 0, sizeof(info));
    copy_string(info.szFileSystem, "UDF", sizeof(info.szFileSystem));
    copy_string(info.szLabel, udfr_label(v->reader), sizeof(info.szLabel));
    info.ulSerial  = udfr_serial(v->reader);
    info.cbSector  = fsi->vpi_bsize;
    info.cbCluster = block;
    info.cClusters = fsi->vpi_totsec * fsi->vpi_bsize / block;
    memcpy(pData, &info, sizeof(info));
    return 0;
}

DOS64_FSD_EXPORT int FS_FLUSHBUF(unsigned short hVPB, unsigned short flag)
{
    volume *v = volume_of(hVPB);

    if(!v) return ERROR_INVALID_DRIVE;

    if(flag == FLUSH_DISCARD) cache_clear(v);

    return 0;
}

// Names and directories.

DOS64_FSD_EXPORT int FS_CHDIR(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pDir,
                              unsigned short iCurDirEnd)
{
    (void)pcdfsd, (void)iCurDirEnd;

    if(flag == CD_FREE) return 0;

    volume     *v = volume_of(pcdfsi->cdi_hVPB);
    udfr_entry *entry;

    if(!v) return ERROR_INVALID_DRIVE;

    if(!(entry = dos64k_alloc(sizeof(*entry)))) return ERROR_NOT_ENOUGH_MEMORY;

    int error = walk(v, flag == CD_VERIFY ? pcdfsi->cdi_curdir : pDir, entry);

    if(!error && !(entry->attributes & UDFR_ATTR_DIRECTORY)) error = ERROR_PATH_NOT_FOUND;

    dos64k_free(entry);
    return error == ERROR_FILE_NOT_FOUND ? ERROR_PATH_NOT_FOUND : error;
}

DOS64_FSD_EXPORT int FS_PATHINFO(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                 unsigned short iCurDirEnd, unsigned short level, char *pData, unsigned short cbData)
{
    (void)pcdfsd, (void)iCurDirEnd;

    volume *v = volume_of(pcdfsi->cdi_hVPB);

    if(!v) return ERROR_INVALID_DRIVE;

    if(flag == PI_SET) return ERROR_WRITE_PROTECT;

    if(flag != PI_RETRIEVE) return ERROR_INVALID_FUNCTION;

    if(level != FIL_DOS64 && level != FIL_CASEPRESERVED) return ERROR_NOT_SUPPORTED;

    udfr_entry *entry = dos64k_alloc(sizeof(*entry));
    int         error = 0;

    if(!entry) return ERROR_NOT_ENOUGH_MEMORY;

    if(level == FIL_CASEPRESERVED)
    {
        // The drive, then each name of the path as the volume records it, found one leading path after another.
        const char *path   = on_volume(pName);
        size_t      length = length_of(path), at = 3, done = 0;
        char       *prefix = dos64k_alloc(CCHMAXPATH);

        if(!prefix)
            error = ERROR_NOT_ENOUGH_MEMORY;
        else if(cbData < 4)
            error = ERROR_BUFFER_OVERFLOW;
        else
        {
            pData[0] = pName[0];
            pData[1] = ':';
            pData[2] = '\\';
            pData[3] = '\0';
        }

        while(!error && done < length)
        {
            while(path[done] == '\\') done++;

            while(done < length && path[done] != '\\') done++;

            if(done >= CCHMAXPATH)
            {
                error = ERROR_INVALID_NAME;
                break;
            }

            memcpy(prefix, path, done);
            prefix[done] = '\0';

            if((error = walk(v, prefix, entry))) break;

            size_t name = length_of(entry->name);

            if(at + (at > 3) + name + 1 > cbData)
            {
                error = ERROR_BUFFER_OVERFLOW;
                break;
            }

            if(at > 3) pData[at++] = '\\';

            memcpy(pData + at, entry->name, name + 1);
            at += name;
        }

        dos64k_free(prefix);
    }
    else if(cbData < sizeof(FILESTATUS_DOS64))
        error = ERROR_BUFFER_OVERFLOW;
    else if(!(error = walk(v, pName, entry)))
    {
        FILESTATUS_DOS64 fs;

        status_of(v, entry, *on_volume(pName) != '\0', &fs);
        memcpy(pData, &fs, sizeof(fs));
    }

    dos64k_free(entry);
    return error;
}

DOS64_FSD_EXPORT int FS_FILEATTRIBUTE(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                      unsigned short iCurDirEnd, unsigned short *pAttr)
{
    (void)pcdfsd, (void)iCurDirEnd;

    volume     *v = volume_of(pcdfsi->cdi_hVPB);
    udfr_entry *entry;

    if(!v) return ERROR_INVALID_DRIVE;

    if(!(entry = dos64k_alloc(sizeof(*entry)))) return ERROR_NOT_ENOUGH_MEMORY;

    int error = walk(v, pName, entry);

    if(!error && flag == FA_SET)
        error = ERROR_WRITE_PROTECT;
    else if(!error && flag != FA_RETRIEVE)
        error = ERROR_INVALID_FUNCTION;
    else if(!error)
        *pAttr = entry->attributes;

    dos64k_free(entry);
    return error;
}

// Searches.

/** Whether the search returns an entry: its attributes allowed, its long or MS-DOS name matching. */
static bool wanted(const search *s, const udfr_entry *e)
{
    unsigned may  = s->attr & (UDFR_ATTR_HIDDEN | UDFR_ATTR_SYSTEM | UDFR_ATTR_DIRECTORY);
    unsigned must = (unsigned)(s->attr >> 8) & 0x37;

    if((e->attributes & (UDFR_ATTR_HIDDEN | UDFR_ATTR_SYSTEM | UDFR_ATTR_DIRECTORY)) & ~may) return false;

    if((e->attributes & must) != must) return false;

    bool dots = is_dots(e->name);

    // Without the non-8.3 bit, only the files whose long name is their MS-DOS name.
    if(!(s->attr & FILE_NON83) && !dots && !same_string(e->name, e->dos_name)) return false;

    return !FSH_WILDMATCH((char *)s->pattern, (char *)e->name) ||
           (!dots && !FSH_WILDMATCH((char *)s->pattern, (char *)e->dos_name));
}

/** The directory's next entry, "." and ".." first in every directory but the root. */
static int next_entry(search *s, udfr_entry *e, unsigned long long *position)
{
    if(s->peeked)
    {
        *e        = s->next;
        *position = s->next_position;
        s->peeked = false;
        return 0;
    }

    if(s->dots != DOT_NONE)
    {
        bool self = s->dots == DOT_SELF;

        *e = self ? s->directory : s->parent;
        copy_string(e->name, self ? "." : "..", sizeof(e->name));
        e->dos_name[0] = '\0';
        *position      = self ? POSITION_SELF : POSITION_PARENT;
        s->dots        = self ? DOT_PARENT : DOT_NONE;
        return 0;
    }

    udfr_status status = udfr_dir_read(s->dir, e);

    if(status == UDFR_OK) *position = e->position;

    return error_of(status);
}

/** Writes one record; false when it does not fit. */
static bool record_out(const volume *v, const udfr_entry *e, unsigned long long position, char **at,
                       unsigned short *left, unsigned short flags)
{
    size_t name   = length_of(e->name);
    size_t needed = FINDBUF_DOS64_SIZE(name) + ((flags & FF_GETPOS) ? sizeof(position) : 0);

    if(needed > *left) return false;

    if(flags & FF_GETPOS)
    {
        memcpy(*at, &position, sizeof(position));
        *at += sizeof(position);
    }

    FINDBUF_DOS64 *record = (FINDBUF_DOS64 *)(void *)*at;

    status_of(v, e, !is_dots(e->name), &record->fs);
    record->cbName = (unsigned short)name;
    memcpy(record->szName, e->name, name + 1);
    *at += FINDBUF_DOS64_SIZE(name);
    *left = (unsigned short)(*left - needed);
    return true;
}

/** Fills @p pData with up to @p *pcMatch matching records, one when it is 0. */
static int find_some(search *s, char *pData, unsigned short cbData, unsigned short *pcMatch, unsigned short level,
                     unsigned short flags)
{
    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    unsigned short count = *pcMatch ? *pcMatch : 1, found = 0, left = cbData;
    char          *at    = pData;
    udfr_entry    *e     = dos64k_alloc(sizeof(*e));
    int            error = 0;

    if(!e) return ERROR_NOT_ENOUGH_MEMORY;

    while(found < count)
    {
        unsigned long long position = 0;

        if((error = next_entry(s, e, &position))) break;

        if(!wanted(s, e)) continue;

        if(!record_out(s->v, e, position, &at, &left, flags))
        {
            // Kept for the next call, which gives it first.
            s->next          = *e;
            s->next_position = position;
            s->peeked        = true;

            if(!found)
            {
                dos64k_free(e);
                *pcMatch = 0;
                return ERROR_BUFFER_OVERFLOW;
            }

            break;
        }

        found++;
    }

    dos64k_free(e);
    *pcMatch = found;

    if(found) return 0;

    return error ? error : ERROR_NO_MORE_FILES;
}

static void search_free(search *s)
{
    if(!s) return;

    udfr_dir_close(s->dir);
    dos64k_free(s);
}

DOS64_FSD_EXPORT int FS_FINDFIRST(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                  unsigned short attr, struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData,
                                  unsigned short cbData, unsigned short *pcMatch, unsigned short level,
                                  unsigned short flags)
{
    (void)pcdfsd, (void)iCurDirEnd;

    volume *v = volume_of(pcdfsi->cdi_hVPB);

    *search_of(pfsfsd) = NULL;

    if(!v) return ERROR_INVALID_DRIVE;

    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    search *s = dos64k_alloc(sizeof(*s));

    if(!s) return ERROR_NOT_ENOUGH_MEMORY;

    char       *dir   = dos64k_alloc(CCHMAXPATH);
    const char *last  = dir ? split(pName, dir, CCHMAXPATH) : NULL;
    int         error = dir ? ERROR_PATH_NOT_FOUND : ERROR_NOT_ENOUGH_MEMORY;

    s->v    = v;
    s->attr = attr;

    if(last && length_of(last) < sizeof(s->pattern))
    {
        copy_string(s->pattern, last, sizeof(s->pattern));
        s->root = !dir[0];
        error   = walk(v, dir, &s->directory);

        if(!error && !(s->directory.attributes & UDFR_ATTR_DIRECTORY)) error = ERROR_PATH_NOT_FOUND;

        if(error == ERROR_FILE_NOT_FOUND) error = ERROR_PATH_NOT_FOUND;
    }

    // ".." shows its parent's entry; a directory of the root, the root's.
    if(!error && !s->root)
    {
        char *parent = dos64k_alloc(CCHMAXPATH);

        if(!parent)
            error = ERROR_NOT_ENOUGH_MEMORY;
        else if(!split(dir, parent, CCHMAXPATH) || walk(v, parent, &s->parent))
            s->parent = v->root;

        dos64k_free(parent);
        s->dots = DOT_SELF;
    }

    dos64k_free(dir);

    if(!error) error = error_of(udfr_dir_open(v->reader, &s->directory, &s->dir));

    if(error)
    {
        dos64k_free(s);
        return error;
    }

    pfsfsi->fsi_hVPB   = pcdfsi->cdi_hVPB;
    *search_of(pfsfsd) = s;
    return find_some(s, pData, cbData, pcMatch, level, flags);
}

DOS64_FSD_EXPORT int FS_FINDNEXT(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                                 unsigned short *pcMatch, unsigned short level, unsigned short flags)
{
    (void)pfsfsi;

    search *s = *search_of(pfsfsd);

    return s ? find_some(s, pData, cbData, pcMatch, level, flags) : ERROR_INVALID_HANDLE;
}

DOS64_FSD_EXPORT int FS_FINDFROMNAME(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                                     unsigned short *pcMatch, unsigned short level, unsigned long long position,
                                     char *pName, unsigned short flags)
{
    (void)pfsfsi, (void)pName;

    search *s = *search_of(pfsfsd);

    if(!s) return ERROR_INVALID_HANDLE;

    // On with the entry after the one at the position: an entry's position is its index in its directory.
    s->peeked = false;

    if(position == POSITION_SELF)
        s->dots = DOT_PARENT;
    else if(position == POSITION_PARENT)
    {
        s->dots = DOT_NONE;
        udfr_dir_seek(s->dir, 0);
    }
    else
    {
        s->dots = DOT_NONE;
        udfr_dir_seek(s->dir, (uint32_t)position + 1);
    }

    return find_some(s, pData, cbData, pcMatch, level, flags);
}

DOS64_FSD_EXPORT int FS_FINDCLOSE(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd)
{
    (void)pfsfsi;

    search_free(*search_of(pfsfsd));
    *search_of(pfsfsd) = NULL;
    return 0;
}

// Files.

DOS64_FSD_EXPORT int FS_OPENCREATE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                   struct sffsi *psffsi, struct sffsd *psffsd, unsigned long ulOpenMode,
                                   unsigned short usOpenFlag, unsigned short *pusAction, unsigned short usAttr,
                                   char *pcEABuf, unsigned short *pfgenflag)
{
    (void)pcdfsd, (void)iCurDirEnd, (void)usAttr, (void)pcEABuf;

    volume    *v = volume_of(pcdfsi->cdi_hVPB);
    open_file *o;

    if(pfgenflag) *pfgenflag = 0;

    *open_of(psffsd) = NULL;

    if(!v) return ERROR_INVALID_DRIVE;

    if(!(o = dos64k_alloc(sizeof(*o)))) return ERROR_NOT_ENOUGH_MEMORY;

    unsigned long access = ulOpenMode & DOS64_OPEN_ACCESS;
    int           error  = walk(v, pName, &o->entry);

    if(error == ERROR_FILE_NOT_FOUND && (usOpenFlag & 0xF0) == OPEN_ACTION_CREATE_IF_NEW)
        error = ERROR_WRITE_PROTECT;
    else if(!error && (o->entry.attributes & UDFR_ATTR_DIRECTORY))
        error = ERROR_ACCESS_DENIED;
    else if(!error && (usOpenFlag & 0x0F) == OPEN_ACTION_FAIL_IF_EXISTS)
        error = ERROR_FILE_EXISTS;
    else if(!error && ((usOpenFlag & 0x0F) == OPEN_ACTION_REPLACE_IF_EXISTS || access == DOS64_OPEN_WRITE ||
                       access == DOS64_OPEN_READ_WRITE))
        error = ERROR_WRITE_PROTECT;

    if(!error) error = error_of(udfr_open(v->reader, &o->entry, &o->file));

    if(error)
    {
        dos64k_free(o);
        return error;
    }

    o->v                  = v;
    psffsi->sfi_sizel     = (long long)o->entry.size;
    psffsi->sfi_positionl = 0;
    psffsi->sfi_ctime     = local_time(&o->entry.created);
    psffsi->sfi_atime     = local_time(&o->entry.accessed);
    psffsi->sfi_mtime     = local_time(&o->entry.modified);
    psffsi->sfi_DOSattr   = o->entry.attributes;
    psffsi->sfi_fileid    = o->entry.id;
    psffsi->sfi_type      = STYPE_FILE;
    *open_of(psffsd)      = o;

    if(pusAction) *pusAction = FILE_EXISTED;

    return 0;
}

DOS64_FSD_EXPORT int FS_READ(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                             unsigned short IOflag)
{
    (void)IOflag;

    open_file *o = *open_of(psffsd);

    if(!o) return ERROR_INVALID_HANDLE;

    size_t      done   = 0;
    udfr_status status = udfr_read(o->file, (uint64_t)psffsi->sfi_positionl, pData, *pLen, &done);

    psffsi->sfi_positionl += (long long)done;
    *pLen = (unsigned long)done;
    return error_of(status);
}

DOS64_FSD_EXPORT int FS_CHGFILEPTRL(struct sffsi *psffsi, struct sffsd *psffsd, long long offset, unsigned short type,
                                    unsigned short IOflag)
{
    (void)psffsd, (void)IOflag;

    if(type > CFP_RELEND) return ERROR_INVALID_FUNCTION;

    long long from = type == CFP_RELBEGIN ? 0 : type == CFP_RELCUR ? psffsi->sfi_positionl : psffsi->sfi_sizel;

    if(from + offset < 0) return ERROR_SEEK;

    psffsi->sfi_positionl = from + offset;
    return 0;
}

DOS64_FSD_EXPORT int FS_FILEINFO(unsigned short flag, struct sffsi *psffsi, struct sffsd *psffsd, unsigned short level,
                                 char *pData, unsigned short cbData, unsigned short IOflag)
{
    (void)psffsi, (void)IOflag;

    open_file *o = *open_of(psffsd);

    if(!o) return ERROR_INVALID_HANDLE;

    if(flag == FI_SET) return ERROR_WRITE_PROTECT;

    if(flag != FI_RETRIEVE) return ERROR_INVALID_FUNCTION;

    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    if(cbData < sizeof(FILESTATUS_DOS64)) return ERROR_BUFFER_OVERFLOW;

    FILESTATUS_DOS64 fs;

    status_of(o->v, &o->entry, true, &fs);
    memcpy(pData, &fs, sizeof(fs));
    return 0;
}

DOS64_FSD_EXPORT int FS_CLOSE(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{
    (void)IOflag, (void)psffsi;

    open_file *o = *open_of(psffsd);

    if(type != FS_CL_FORSYS || !o) return 0;

    udfr_close(o->file);
    dos64k_free(o);
    *open_of(psffsd) = NULL;
    return 0;
}

DOS64_FSD_EXPORT int FS_COMMIT(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{
    (void)type, (void)IOflag, (void)psffsi, (void)psffsd;

    return 0;
}

DOS64_FSD_EXPORT void FS_EXIT(unsigned short uid, unsigned long long pid, unsigned short pdb)
{ (void)uid, (void)pid, (void)pdb; }

DOS64_FSD_EXPORT int FS_PROCESSNAME(char *pNameBuf)
{
    (void)pNameBuf;

    return 0;
}

DOS64_FSD_EXPORT int FS_SHUTDOWN(unsigned short type, unsigned long reserved)
{
    (void)type, (void)reserved;

    return 0;
}

DOS64_FSD_EXPORT int FS_FSCTL(union argdat *pArgDat, unsigned short iArgType, unsigned short func, char *pParm,
                              unsigned long lenParm, unsigned long *plenParmIO, char *pData, unsigned long lenData,
                              unsigned long *plenDataIO)
{
    (void)pArgDat, (void)pParm, (void)lenParm, (void)plenParmIO;

    switch(func)
    {
        case FSCTL_FUNC_EASIZE:
        {
            unsigned short sizes[2] = {0, 0};

            if(lenData < sizeof(sizes)) return ERROR_BUFFER_OVERFLOW;

            memcpy(pData, sizes, sizeof(sizes));

            if(plenDataIO) *plenDataIO = sizeof(sizes);

            return 0;
        }
        // UDF's names do not depend on the code page: MS-DOS names are ASCII and long names Unicode.
        case FSCTL_FUNC_CODEPAGE:
            return 0;
        case FSCTL_FUNC_RECODE:
            if(iArgType != FSCTL_ARG_CURNAME || !pData || !lenData) return ERROR_INVALID_PARAMETER;

            if(plenDataIO) *plenDataIO = (unsigned long)length_of(pData) + 1;

            return 0;
        default:
            return ERROR_NOT_SUPPORTED;
    }
}

// What a read-only volume refuses.

DOS64_FSD_EXPORT int FS_DELETE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pFile, unsigned short iCurDirEnd)
{
    (void)pcdfsi, (void)pcdfsd, (void)pFile, (void)iCurDirEnd;

    return ERROR_WRITE_PROTECT;
}

DOS64_FSD_EXPORT int FS_MKDIR(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                              char *pEABuf, unsigned short flags)
{
    (void)pcdfsi, (void)pcdfsd, (void)pName, (void)iCurDirEnd, (void)pEABuf, (void)flags;

    return ERROR_WRITE_PROTECT;
}

DOS64_FSD_EXPORT int FS_MOVE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc, unsigned short iSrcCurDirEnd,
                             char *pDst, unsigned short iDstCurDirEnd, unsigned short flags)
{
    (void)pcdfsi, (void)pcdfsd, (void)pSrc, (void)iSrcCurDirEnd, (void)pDst, (void)iDstCurDirEnd, (void)flags;

    return ERROR_WRITE_PROTECT;
}

DOS64_FSD_EXPORT int FS_RMDIR(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd)
{
    (void)pcdfsi, (void)pcdfsd, (void)pName, (void)iCurDirEnd;

    return ERROR_WRITE_PROTECT;
}

DOS64_FSD_EXPORT int FS_NEWSIZEL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned long long len,
                                 unsigned short IOflag)
{
    (void)psffsi, (void)psffsd, (void)len, (void)IOflag;

    return ERROR_WRITE_PROTECT;
}

DOS64_FSD_EXPORT int FS_WRITE(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                              unsigned short IOflag)
{
    (void)psffsi, (void)psffsd, (void)pData, (void)IOflag;

    *pLen = 0;
    return ERROR_WRITE_PROTECT;
}

DOS64_FSD_EXPORT int FS_COPY(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc,
                             unsigned short iSrcCurDirEnd, char *pDst, unsigned short iDstCurDirEnd,
                             unsigned short nameType)
{
    (void)flag, (void)pcdfsi, (void)pcdfsd, (void)pSrc, (void)iSrcCurDirEnd, (void)pDst, (void)iDstCurDirEnd,
        (void)nameType;

    return ERROR_CANNOT_COPY;
}

// What a local file system without locks, devices or a network does not do.

DOS64_FSD_EXPORT int FS_ATTACH(unsigned short flag, char *pDev, struct vpfsd *pvpfsd, struct cdfsd *pcdfsd, void *pParm,
                               unsigned short *pLen)
{
    (void)flag, (void)pDev, (void)pvpfsd, (void)pcdfsd, (void)pParm, (void)pLen;

    return ERROR_NOT_SUPPORTED;
}

DOS64_FSD_EXPORT int FS_FILELOCKSL(struct sffsi *psffsi, struct sffsd *psffsd, struct filelockl *pUnLockRange,
                                   struct filelockl *pLockRange, unsigned long timeout, unsigned long flags)
{
    (void)psffsi, (void)psffsd, (void)pUnLockRange, (void)pLockRange, (void)timeout, (void)flags;

    return ERROR_NOT_SUPPORTED;
}

DOS64_FSD_EXPORT int FS_IOCTL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned short cat, unsigned short func,
                              char *pParm, unsigned long lenMaxParm, unsigned long *plenInOutParm, char *pData,
                              unsigned long lenMaxData, unsigned long *plenInOutData)
{
    (void)psffsi, (void)psffsd, (void)cat, (void)func, (void)pParm, (void)lenMaxParm, (void)plenInOutParm, (void)pData,
        (void)lenMaxData, (void)plenInOutData;

    return ERROR_NOT_SUPPORTED;
}

DOS64_FSD_EXPORT int FS_VERIFYUNCNAME(unsigned short flag, char *pName)
{
    (void)flag, (void)pName;

    return ERROR_NOT_SUPPORTED;
}