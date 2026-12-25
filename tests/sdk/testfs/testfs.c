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
 * @file testfs.c
 * @brief TESTFS.IFS: a test file system driver, reading a small volume format of its own, for the IFS manager (D392).
 *
 * A TESTFS volume is a partition whose first sector starts with "D64TSTFS": its version (1), its number of files (16 at
 * most), its serial number and its label; its second sector holds the files' entries, 32 bytes each: an 8.3 name, the
 * attributes, the date and time, the size and the first sector, from which each file's data follows. One directory,
 * the root, and nothing is ever written: the volume is read-only. tests/lemu/m30-ifs/mktestfs.py writes one.
 *
 * Each IFS= line or DEVLOAD naming the driver makes an instance, whose parameters FS_INIT reads:
 *
 * - /ONLY:pattern: the instance shows only the files whose names match the pattern, as DIR matches them.
 * - /LABEL:label: the instance takes only volumes of that label, refusing the others in FS_MOUNT.
 * - /FAIL: FS_INIT fails, as a driver that cannot start does; another parameter is refused, as a bad command line.
 *
 * What FS_INIT is given goes to the console and the kernel log, as "TESTFS.IFS: ...".
 */

#include <stdbool.h>
#include <stdint.h>

#include <dos64/ifs.h>

#define SECTOR    512
#define MAX_FILES 16  ///< The entries of the second sector.
#define INSTANCES 8

DOS64_FSD_EXPORT char          FS_NAME[]    = "TESTFS";
DOS64_FSD_EXPORT unsigned long FS_ATTRIBUTE = FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);

/** What an instance was made with. */
static struct
{
    bool made;
    char only[64];   ///< The pattern of the files it shows, "" for all.
    char label[32];  ///< The label of the volumes it takes, "" for any.
} instances[INSTANCES];

/** A file's entry, as the volume's second sector keeps it. */
typedef struct
{
    char       name[13];
    uint8_t    attributes;
    dos64_time time;
    uint32_t   size;
    uint32_t   start;
} entry;

/** A volume mounted, which its VPB's vpi_work points to. */
typedef struct
{
    unsigned short instance;
    uint32_t       files;
    uint32_t       serial;
    char           label[32];
    entry          entries[MAX_FILES];
} volume;

/** A search, which its fsd_work points to. */
typedef struct
{
    unsigned short hvpb;
    unsigned short attributes;
    uint32_t       next;  ///< The index of the entry to look at next.
    char           pattern[CCHMAXPATH];
} search;

static uint8_t sector_buffer[SECTOR];  ///< The kernel runs one operation at a time: one buffer does.

static void copy(void *to, const void *from, uint64_t bytes)
{
    for(uint64_t i = 0; i < bytes; i++) ((uint8_t *)to)[i] = ((const uint8_t *)from)[i];
}

static void zero(void *to, uint64_t bytes)
{
    for(uint64_t i = 0; i < bytes; i++) ((uint8_t *)to)[i] = 0;
}

static uint64_t length_of(const char *s)
{
    uint64_t n = 0;

    while(s[n]) n++;

    return n;
}

/** Copies a string into @p size bytes, cut short if needed. */
static void copy_string(char *to, const char *from, uint64_t size)
{
    uint64_t n = 0;

    for(; n + 1 < size && from[n]; n++) to[n] = from[n];

    to[n] = '\0';
}

static char upper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c; }

static bool same_name(const char *a, const char *b)
{
    for(; *a && *b; a++, b++)
        if(upper(*a) != upper(*b)) return false;

    return *a == *b;
}

/** What follows @p name, "/ONLY:" written in any case, at the start of @p word; NULL when the word is not that switch.
 */
static const char *switch_value(const char *word, const char *name)
{
    for(; *name; word++, name++)
        if(upper(*word) != *name) return NULL;

    return word;
}

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/** The volume of a VPB, or NULL. */
static volume *volume_of(unsigned short hvpb)
{
    struct vpfsi *fsi;
    struct vpfsd *fsd;
    volume       *v;

    if(FSH_GETVOLPARM(hvpb, &fsi, &fsd)) return NULL;

    copy(&v, fsd->vpi_work, sizeof(v));
    return v;
}

/** Reads one sector of the volume. */
static int read_sector(unsigned short hvpb, unsigned long long sector, void *buffer)
{
    unsigned long count = 1;

    return FSH_DOVOLIO(DVIO_OPREAD, DVIO_ALLOWFAIL, hvpb, buffer, &count, sector);
}

/** Whether the volume's instance shows the file. */
static bool shown(const volume *v, const entry *e)
{
    const char *only = instances[v->instance].only;

    return !only[0] || !FSH_WILDMATCH((char *)only, (char *)e->name);
}

/**
 * The name below the root of a canonical "X:\NAME": "" for the root; NULL for a name in a directory, as the volume
 * has none but the root.
 */
static const char *below_root(const char *name)
{
    if(name[0] && name[1] == ':') name += 2;

    if(*name == '\\') name++;

    for(const char *c = name; *c; c++)
        if(*c == '\\') return NULL;

    return name;
}

/** The file of a name, which the instance shows, or -1. */
static int find(const volume *v, const char *name)
{
    for(uint32_t i = 0; i < v->files; i++)
        if(shown(v, &v->entries[i]) && same_name(v->entries[i].name, name)) return (int)i;

    return -1;
}

static void status_of(const volume *v, int index, FILESTATUS_DOS64 *fs)
{
    zero(fs, sizeof(*fs));

    if(index < 0)
    {
        fs->attrFile = 0x10;
        return;
    }

    const entry *e = &v->entries[index];

    fs->ftCreation = fs->ftLastAccess = fs->ftLastWrite = e->time;
    fs->cbFile                                          = e->size;
    fs->cbFileAlloc                                     = (e->size + SECTOR - 1) / SECTOR * SECTOR;
    fs->ullFileId                                       = (unsigned long long)index + 1;
    fs->attrFile                                        = e->attributes;
    copy_string(fs->szShortName, e->name, sizeof(fs->szShortName));
}

DOS64_FSD_EXPORT int FS_INIT(char *szParm, const dos64_driver_info *pInfo, void *pMiniFSD, unsigned short usInstance)
{
    (void)pInfo, (void)pMiniFSD;

    dos64k_print("TESTFS.IFS: instance %u, parameters \"%s\"", usInstance, szParm ? szParm : "");

    if(usInstance >= INSTANCES)
    {
        dos64k_print("TESTFS.IFS: no more than %d instances", INSTANCES);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    zero(&instances[usInstance], sizeof(instances[0]));

    for(char *p = szParm; p && *p;)
    {
        while(*p == ' ' || *p == '\t') p++;

        if(!*p) break;

        char *word = p;

        while(*p && *p != ' ' && *p != '\t') p++;

        if(*p) *p++ = '\0';

        const char *value;

        if((value = switch_value(word, "/ONLY:")))
            copy_string(instances[usInstance].only, value, sizeof(instances[0].only));
        else if((value = switch_value(word, "/LABEL:")))
            copy_string(instances[usInstance].label, value, sizeof(instances[0].label));
        else if(same_name(word, "/FAIL"))
        {
            dos64k_print("TESTFS.IFS: /FAIL: FS_INIT fails");
            return ERROR_GEN_FAILURE;
        }
        else
        {
            // Refused, saying nothing on the console, as the kernel tells the user (D279).
            dos64k_log("TESTFS.IFS: unknown parameter %s", word);
            return ERROR_INVALID_PARAMETER;
        }
    }

    instances[usInstance].made = true;
    return 0;
}

DOS64_FSD_EXPORT int FS_MOUNT(unsigned short flag, struct vpfsi *pvpfsi, struct vpfsd *pvpfsd, unsigned short hVPB,
                              char *pBoot)
{
    volume *v;

    if(flag == MOUNT_RELEASE)
    {
        copy(&v, pvpfsd->vpi_work, sizeof(v));
        dos64k_free(v);
        zero(pvpfsd->vpi_work, sizeof(pvpfsd->vpi_work));
        return 0;
    }

    if(flag != MOUNT_MOUNT) return 0;

    const uint8_t *boot     = (const uint8_t *)pBoot;
    unsigned short instance = pvpfsi->vpi_instance;

    if(pvpfsi->vpi_bsize != SECTOR || instance >= INSTANCES || !instances[instance].made)
        return ERROR_VOLUME_NOT_MOUNTED;

    static const char magic[8] = {'D', '6', '4', 'T', 'S', 'T', 'F', 'S'};

    for(int i = 0; i < 8; i++)
        if(boot[i] != (uint8_t)magic[i]) return ERROR_VOLUME_NOT_MOUNTED;

    if(get32(boot + 8) != 1 || get32(boot + 12) > MAX_FILES) return ERROR_VOLUME_NOT_MOUNTED;

    char label[32];

    copy_string(label, (const char *)boot + 20, sizeof(label));

    // An instance given a label refuses the volumes of other labels.
    if(instances[instance].label[0] && !same_name(instances[instance].label, label))
    {
        dos64k_log("TESTFS.IFS: instance %u refuses volume %s", instance, label);
        return ERROR_VOLUME_NOT_MOUNTED;
    }

    if(!(v = dos64k_alloc(sizeof(*v)))) return ERROR_NOT_ENOUGH_MEMORY;

    zero(v, sizeof(*v));
    v->instance = instance;
    v->files    = get32(boot + 12);
    v->serial   = get32(boot + 16);
    copy_string(v->label, label, sizeof(v->label));

    int error = read_sector(hVPB, 1, sector_buffer);

    if(error)
    {
        dos64k_free(v);
        return error;
    }

    for(uint32_t i = 0; i < v->files; i++)
    {
        const uint8_t *p = sector_buffer + i * 32;
        entry         *e = &v->entries[i];

        copy_string(e->name, (const char *)p, sizeof(e->name));
        e->attributes = p[13];
        e->time       = (dos64_time){(uint16_t)(p[14] | p[15] << 8), p[16], p[17], p[18], p[19], p[20], 0};
        e->size       = get32(p + 24);
        e->start      = get32(p + 28);
    }

    pvpfsi->vpi_vid = v->serial;
    copy_string(pvpfsi->vpi_text, v->label, sizeof(pvpfsi->vpi_text));
    copy(pvpfsd->vpi_work, &v, sizeof(v));
    dos64k_log("TESTFS.IFS: instance %u mounts volume %s, %u files", instance, label, (unsigned)v->files);
    return 0;
}

DOS64_FSD_EXPORT int FS_FSINFO(unsigned short flag, unsigned short hVPB, char *pData, unsigned short cbData,
                               unsigned short level)
{
    volume       *v = volume_of(hVPB);
    struct vpfsi *fsi;

    if(!v || FSH_GETVOLPARM(hVPB, &fsi, NULL)) return ERROR_INVALID_PARAMETER;

    if(flag == INFO_SET) return ERROR_WRITE_PROTECT;

    if(level != FSIL_DOS64) return ERROR_NOT_SUPPORTED;

    if(cbData < sizeof(FSINFO_DOS64)) return ERROR_BUFFER_OVERFLOW;

    FSINFO_DOS64 *info = (FSINFO_DOS64 *)(void *)pData;

    zero(info, sizeof(*info));
    copy_string(info->szFileSystem, "TESTFS", sizeof(info->szFileSystem));
    copy_string(info->szLabel, v->label, sizeof(info->szLabel));
    info->ulSerial  = v->serial;
    info->cbSector  = SECTOR;
    info->cbCluster = SECTOR;
    info->cClusters = fsi->vpi_totsec;
    return 0;
}

DOS64_FSD_EXPORT int FS_PATHINFO(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                 unsigned short iCurDirEnd, unsigned short level, char *pData, unsigned short cbData)
{
    (void)pcdfsd, (void)iCurDirEnd;

    volume     *v    = volume_of(pcdfsi->cdi_hVPB);
    const char *name = below_root(pName);

    if(!v) return ERROR_INVALID_PARAMETER;

    if(!name) return ERROR_PATH_NOT_FOUND;

    int index = name[0] ? find(v, name) : -1;

    if(name[0] && index < 0) return ERROR_FILE_NOT_FOUND;

    if(flag == PI_SET) return ERROR_WRITE_PROTECT;

    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    if(cbData < sizeof(FILESTATUS_DOS64)) return ERROR_BUFFER_OVERFLOW;

    status_of(v, index, (FILESTATUS_DOS64 *)(void *)pData);
    return 0;
}

/** Writes the next record that matches, led by its position: 1 when one was written, 0 at the end. */
static int next_record(search *s, char *pData, unsigned short cbData, unsigned short flags)
{
    volume *v = volume_of(s->hvpb);

    if(!v) return 0;

    while(s->next < v->files)
    {
        uint32_t     index = s->next++;
        const entry *e     = &v->entries[index];
        unsigned     must  = (s->attributes >> 8) & 0x37;

        if(!shown(v, e) || (e->attributes & must) != must || FSH_WILDMATCH(s->pattern, (char *)e->name)) continue;

        uint64_t           name   = length_of(e->name);
        unsigned long long place  = (unsigned long long)index + 1;
        uint64_t           needed = FINDBUF_DOS64_SIZE(name) + ((flags & FF_GETPOS) ? sizeof(place) : 0);

        if(needed > cbData) return -ERROR_BUFFER_OVERFLOW;

        if(flags & FF_GETPOS)
        {
            copy(pData, &place, sizeof(place));
            pData += sizeof(place);
        }

        FINDBUF_DOS64 *record = (FINDBUF_DOS64 *)(void *)pData;

        status_of(v, (int)index, &record->fs);
        record->cbName = (unsigned short)name;
        copy(record->szName, e->name, name + 1);
        return 1;
    }

    return 0;
}

/** Fills one record, as the kernel asks one at a time. */
static int find_some(search *s, char *pData, unsigned short cbData, unsigned short *pcMatch, unsigned short level,
                     unsigned short flags)
{
    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    int found = next_record(s, pData, cbData, flags);

    if(found < 0) return -found;

    *pcMatch = (unsigned short)found;
    return found ? 0 : ERROR_NO_MORE_FILES;
}

static search *search_of(struct fsfsd *pfsfsd)
{
    search *s;

    copy(&s, pfsfsd->fsd_work, sizeof(s));
    return s;
}

DOS64_FSD_EXPORT int FS_FINDFIRST(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                  unsigned short attr, struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData,
                                  unsigned short cbData, unsigned short *pcMatch, unsigned short level,
                                  unsigned short flags)
{
    (void)pcdfsd, (void)iCurDirEnd;

    const char *pattern = below_root(pName);
    search     *s;

    if(!volume_of(pcdfsi->cdi_hVPB)) return ERROR_INVALID_PARAMETER;

    if(!pattern) return ERROR_PATH_NOT_FOUND;

    if(!(s = dos64k_alloc(sizeof(*s)))) return ERROR_NOT_ENOUGH_MEMORY;

    zero(s, sizeof(*s));
    s->hvpb       = pfsfsi->fsi_hVPB;
    s->attributes = attr;
    copy_string(s->pattern, pattern[0] ? pattern : "*", sizeof(s->pattern));
    copy(pfsfsd->fsd_work, &s, sizeof(s));
    return find_some(s, pData, cbData, pcMatch, level, flags);
}

DOS64_FSD_EXPORT int FS_FINDNEXT(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                                 unsigned short *pcMatch, unsigned short level, unsigned short flags)
{
    (void)pfsfsi;

    return find_some(search_of(pfsfsd), pData, cbData, pcMatch, level, flags);
}

DOS64_FSD_EXPORT int FS_FINDFROMNAME(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                                     unsigned short *pcMatch, unsigned short level, unsigned long long position,
                                     char *pName, unsigned short flags)
{
    (void)pfsfsi, (void)pName;

    search *s = search_of(pfsfsd);

    // A position is the entry's index and one: the search goes on with the entry after it.
    s->next = (uint32_t)position;
    return find_some(s, pData, cbData, pcMatch, level, flags);
}

DOS64_FSD_EXPORT int FS_FINDCLOSE(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd)
{
    (void)pfsfsi;

    dos64k_free(search_of(pfsfsd));
    zero(pfsfsd->fsd_work, sizeof(pfsfsd->fsd_work));
    return 0;
}

DOS64_FSD_EXPORT int FS_OPENCREATE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                   struct sffsi *psffsi, struct sffsd *psffsd, unsigned long ulOpenMode,
                                   unsigned short usOpenFlag, unsigned short *pusAction, unsigned short usAttr,
                                   char *pcEABuf, unsigned short *pfgenflag)
{
    (void)pcdfsd, (void)iCurDirEnd, (void)usAttr, (void)pcEABuf;

    volume     *v    = volume_of(pcdfsi->cdi_hVPB);
    const char *name = below_root(pName);

    if(!v) return ERROR_INVALID_PARAMETER;

    if(!name) return ERROR_PATH_NOT_FOUND;

    if(!name[0]) return ERROR_ACCESS_DENIED;

    int index = find(v, name);

    if(index < 0) return usOpenFlag & OPEN_ACTION_CREATE_IF_NEW ? ERROR_WRITE_PROTECT : ERROR_FILE_NOT_FOUND;

    if((usOpenFlag & 0x0F) == OPEN_ACTION_FAIL_IF_EXISTS) return ERROR_FILE_EXISTS;

    unsigned long access = ulOpenMode & DOS64_OPEN_ACCESS;

    if((usOpenFlag & 0x0F) == OPEN_ACTION_REPLACE_IF_EXISTS || access == DOS64_OPEN_WRITE ||
       access == DOS64_OPEN_READ_WRITE)
        return ERROR_WRITE_PROTECT;

    const entry *e = &v->entries[index];

    psffsi->sfi_ctime = psffsi->sfi_atime = psffsi->sfi_mtime = e->time;
    psffsi->sfi_sizel                                         = e->size;
    psffsi->sfi_positionl                                     = 0;
    psffsi->sfi_type                                          = STYPE_FILE;
    psffsi->sfi_DOSattr                                       = e->attributes;
    psffsi->sfi_fileid                                        = (unsigned long long)index + 1;
    zero(psffsd->sfd_work, sizeof(psffsd->sfd_work));
    copy(psffsd->sfd_work, &index, sizeof(index));
    *pusAction = FILE_EXISTED;

    if(pfgenflag) *pfgenflag = 0;

    return 0;
}

/** The file of an open file's entry. */
static const entry *file_of(const struct sffsi *psffsi, const struct sffsd *psffsd, int *index)
{
    volume *v = volume_of(psffsi->sfi_hVPB);

    copy(index, psffsd->sfd_work, sizeof(*index));
    return v && *index >= 0 && (uint32_t)*index < v->files ? &v->entries[*index] : NULL;
}

DOS64_FSD_EXPORT int FS_READ(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                             unsigned short IOflag)
{
    (void)IOflag;

    int          index;
    const entry *e = file_of(psffsi, psffsd, &index);

    if(!e) return ERROR_INVALID_HANDLE;

    unsigned long long position = (unsigned long long)psffsi->sfi_positionl;
    unsigned long      wanted = *pLen, done = 0;

    *pLen = 0;

    if(position >= e->size) return 0;

    if(wanted > e->size - position) wanted = (unsigned long)(e->size - position);

    while(done < wanted)
    {
        unsigned long long at     = position + done;
        unsigned long      offset = (unsigned long)(at % SECTOR), part = SECTOR - offset;
        int                error = read_sector(psffsi->sfi_hVPB, e->start + at / SECTOR, sector_buffer);

        if(error) return error;

        if(part > wanted - done) part = wanted - done;

        copy(pData + done, sector_buffer + offset, part);
        done += part;
    }

    *pLen                 = done;
    psffsi->sfi_positionl = (long long)(position + done);
    return 0;
}

DOS64_FSD_EXPORT int FS_CHGFILEPTRL(struct sffsi *psffsi, struct sffsd *psffsd, long long offset, unsigned short type,
                                    unsigned short IOflag)
{
    (void)psffsd, (void)IOflag;

    long long from = type == CFP_RELBEGIN ? 0 : type == CFP_RELCUR ? psffsi->sfi_positionl : psffsi->sfi_sizel;

    if(type > CFP_RELEND) return ERROR_INVALID_FUNCTION;

    psffsi->sfi_positionl = from + offset;
    return 0;
}

DOS64_FSD_EXPORT int FS_FILEINFO(unsigned short flag, struct sffsi *psffsi, struct sffsd *psffsd, unsigned short level,
                                 char *pData, unsigned short cbData, unsigned short IOflag)
{
    (void)IOflag;

    int          index;
    const entry *e = file_of(psffsi, psffsd, &index);

    if(!e) return ERROR_INVALID_HANDLE;

    if(flag == FI_SET) return ERROR_WRITE_PROTECT;

    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    if(cbData < sizeof(FILESTATUS_DOS64)) return ERROR_BUFFER_OVERFLOW;

    status_of(volume_of(psffsi->sfi_hVPB), index, (FILESTATUS_DOS64 *)(void *)pData);
    return 0;
}

DOS64_FSD_EXPORT int FS_FILEATTRIBUTE(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                      unsigned short iCurDirEnd, unsigned short *pAttr)
{
    (void)pcdfsd, (void)iCurDirEnd;

    volume     *v    = volume_of(pcdfsi->cdi_hVPB);
    const char *name = below_root(pName);

    if(!v) return ERROR_INVALID_PARAMETER;

    if(!name) return ERROR_PATH_NOT_FOUND;

    int index = name[0] ? find(v, name) : -1;

    if(name[0] && index < 0) return ERROR_FILE_NOT_FOUND;

    if(flag == FA_SET) return ERROR_WRITE_PROTECT;

    *pAttr = index < 0 ? 0x10 : v->entries[index].attributes;
    return 0;
}

DOS64_FSD_EXPORT int FS_CHDIR(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pDir,
                              unsigned short iCurDirEnd)
{
    (void)pcdfsi, (void)pcdfsd, (void)pDir, (void)iCurDirEnd;

    // The root is never passed, and the volume has no other directory.
    return flag == CD_EXPLICIT ? ERROR_PATH_NOT_FOUND : 0;
}

DOS64_FSD_EXPORT int FS_CLOSE(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{
    (void)type, (void)IOflag, (void)psffsi, (void)psffsd;

    return 0;
}

DOS64_FSD_EXPORT int FS_COMMIT(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd)
{
    (void)type, (void)IOflag, (void)psffsi, (void)psffsd;

    return 0;
}

DOS64_FSD_EXPORT int FS_FLUSHBUF(unsigned short hVPB, unsigned short flag)
{
    (void)hVPB, (void)flag;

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

DOS64_FSD_EXPORT int FS_FSCTL(union argdat *pArgDat, unsigned short iArgType, unsigned short func, char *pParm,
                              unsigned long lenParm, unsigned long *plenParmIO, char *pData, unsigned long lenData,
                              unsigned long *plenDataIO)
{
    (void)pArgDat, (void)iArgType, (void)func, (void)pParm, (void)lenParm, (void)plenParmIO, (void)pData, (void)lenData,
        (void)plenDataIO;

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