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
 * @file ifs.c
 * @brief The IFS manager's router: file system drivers, their volumes, and the calls to their FS_* entry points (D392).
 */

#include <base/string.h>

#include "fs/ifs.h"

static ifs_fsd *fsds;  ///< In FS_MOUNT's poll order.
static ifs_vpb  vpbs[IFS_VPBS];
static bool     io_failed;  ///< FSH_DOVOLIO met a device's error during the FSD's call.

void ifs_register(ifs_fsd *fsd)
{
    ifs_fsd **link = &fsds;

    while(*link) link = &(*link)->next;

    fsd->next = NULL;
    *link     = fsd;
}

const ifs_fsd *ifs_find_fsd(const char *name)
{
    for(const ifs_fsd *f = fsds; f; f = f->next)
        if(!base_strcasecmp(f->name, name)) return f;

    return NULL;
}

const ifs_fsd *ifs_next_fsd(const ifs_fsd *fsd) { return fsd ? fsd->next : fsds; }

ifs_vpb *ifs_vpb_get(unsigned short hvpb)
{ return hvpb >= 1 && hvpb <= IFS_VPBS && vpbs[hvpb - 1].fsd ? &vpbs[hvpb - 1] : NULL; }

const ifs_fsd *ifs_fsd_of(unsigned short hvpb)
{
    ifs_vpb *v = ifs_vpb_get(hvpb);

    return v ? v->fsd : NULL;
}

void ifs_note_io_failure(void) { io_failed = true; }

/** Before each call of an FSD: no device's error met yet. */
static void begin(void) { io_failed = false; }

fs_status ifs_status(int error)
{
    if(!error) return FS_OK;

    // The device failed under the FSD: the error is the device's, which the kernel noted.
    if(io_failed) return FS_IO_ERROR;

    switch(error)
    {
        case ERROR_NO_MORE_FILES:
            return FS_END;
        case ERROR_FILE_NOT_FOUND:
            return FS_NOT_FOUND;
        case ERROR_PATH_NOT_FOUND:
            return FS_NOT_DIRECTORY;
        case ERROR_ACCESS_DENIED:
            return FS_LOCKED;
        case ERROR_FILE_EXISTS:
            return FS_EXISTS;
        case ERROR_DIR_NOT_EMPTY:
            return FS_NOT_EMPTY;
        case ERROR_DISK_FULL:
        case 112:  // OS/2's ERROR_DISK_FULL.
            return FS_NO_SPACE;
        case ERROR_WRITE_PROTECT:
            return FS_READ_ONLY;
        case ERROR_INVALID_NAME:
        case 206:  // OS/2's ERROR_FILENAME_EXCED_RANGE.
            return FS_NAME_INVALID;
        case ERROR_NOT_ENOUGH_MEMORY:
            return FS_NO_MEMORY;
        case ERROR_NOT_SUPPORTED:
        case ERROR_INVALID_FUNCTION:
            return FS_UNSUPPORTED;
        case ERROR_NOT_READY:
            return FS_NOT_READY;
        case ERROR_INVALID_PASSWORD:
            return FS_BAD_PASSWORD;
        case ERROR_SHARING_VIOLATION:
            return FS_SHARING_VIOLATION;
        case ERROR_LOCK_VIOLATION:
            return FS_LOCK_VIOLATION;
        case ERROR_VOLUME_NOT_MOUNTED:
            return FS_NOT_FS;
        default:
            return FS_CORRUPT;
    }
}

/** A free VPB, made ready for @p fsd: 0 when none is. */
static unsigned short new_vpb(const ifs_fsd *fsd, int drive)
{
    for(unsigned short h = 1; h <= IFS_VPBS; h++)
        if(!vpbs[h - 1].fsd)
        {
            ifs_vpb *v = &vpbs[h - 1];

            base_memset(v, 0, sizeof(*v));
            v->fsd           = fsd;
            v->fsi.vpi_drive = (unsigned char)drive;
            return h;
        }

    return 0;
}

unsigned short ifs_vpb_new(const ifs_fsd *fsd, int drive) { return new_vpb(fsd, drive); }

fs_status ifs_mount(void *device, uint32_t bsize, uint64_t sectors, uint16_t flags, int drive, const void *boot,
                    unsigned short *hvpb)
{
    fs_status result = FS_NOT_FS;

    for(const ifs_fsd *f = fsds; f; f = f->next)
    {
        if((f->attribute & FSA_REMOTE) || !f->mount) continue;

        unsigned short h = new_vpb(f, drive);

        if(!h) return FS_NO_MEMORY;

        ifs_vpb *v        = &vpbs[h - 1];
        v->fsi.vpi_hDEV   = device;
        v->fsi.vpi_bsize  = bsize;
        v->fsi.vpi_totsec = sectors;
        v->fsi.vpi_flags  = flags;

        begin();

        int error = f->mount(MOUNT_MOUNT, &v->fsi, &v->fsd_part, h, (char *)boot);

        if(!error)
        {
            *hvpb = h;
            return FS_OK;
        }

        v->fsd = NULL;

        // A device that failed is no volume of any FSD: the poll ends with its error.
        if(io_failed) return FS_IO_ERROR;

        if(ifs_status(error) != FS_NOT_FS) result = ifs_status(error);
    }

    return result == FS_CORRUPT || result == FS_UNSUPPORTED ? FS_NOT_FS : result;
}

void ifs_volume_removed(unsigned short hvpb)
{
    ifs_vpb *v = ifs_vpb_get(hvpb);

    if(!v || v->removed) return;

    v->removed = true;
    begin();

    if(v->fsd->mount) v->fsd->mount(MOUNT_VOL_REMOVED, &v->fsi, &v->fsd_part, hvpb, NULL);
}

void ifs_release(unsigned short hvpb)
{
    ifs_vpb *v = ifs_vpb_get(hvpb);

    if(!v) return;

    begin();

    if(v->fsd->mount) v->fsd->mount(MOUNT_RELEASE, &v->fsi, &v->fsd_part, hvpb, NULL);

    v->fsd = NULL;
}

bool ifs_same_volume(unsigned short a, unsigned short b)
{
    ifs_vpb *x = ifs_vpb_get(a), *y = ifs_vpb_get(b);

    return x && y && x->fsd == y->fsd && x->fsi.vpi_vid == y->fsi.vpi_vid &&
           !base_strcmp(x->fsi.vpi_text, y->fsi.vpi_text);
}

/** The FSD of a target's VPB, made ready to be called; NULL when the VPB is gone. */
static const ifs_fsd *fsd_of(unsigned short hvpb)
{
    ifs_vpb *v = ifs_vpb_get(hvpb);

    begin();
    return v ? v->fsd : NULL;
}

static fs_time time_in(const dos64_time *t)
{ return (fs_time){t->year, t->month, t->day, t->hour, t->minute, t->second, t->hundredths}; }

static dos64_time time_out(const fs_time *t)
{ return (dos64_time){t->year, t->month, t->day, t->hour, t->minute, t->second, t->hundredths}; }

/** An entry as a FIL_DOS64 record tells it, its id the file's. */
static void entry_of(const FILESTATUS_DOS64 *fs, const char *name, fs_entry *entry)
{
    base_memset(entry, 0, sizeof(*entry));
    base_strlcpy(entry->name, name, sizeof(entry->name));
    base_strlcpy(entry->short_name, fs->szShortName, sizeof(entry->short_name));
    entry->attributes   = (uint8_t)fs->attrFile;
    entry->size         = fs->cbFile;
    entry->created      = time_in(&fs->ftCreation);
    entry->modified     = time_in(&fs->ftLastWrite);
    entry->accessed     = time_in(&fs->ftLastAccess);
    entry->drdos_rights = fs->usDrDosRights;
    entry->drdos_hash   = fs->usDrDosHash;
    entry->id           = fs->ullFileId;
    entry->position     = fs->ullFileId;
}

/** The last name of a canonical path, or its root's "\". */
static const char *last_name(const char *name)
{
    const char *last = base_strrchr(name, '\\');

    return last && last[1] ? last + 1 : "\\";
}

fs_status ifs_info(ifs_target *t, fs_entry *entry)
{
    const ifs_fsd   *f = fsd_of(t->hvpb);
    FILESTATUS_DOS64 fs;

    if(!f || !f->pathinfo) return FS_NOT_FOUND;

    fs_status status = ifs_status(
        f->pathinfo(PI_RETRIEVE, &t->cdfsi, &t->cdfsd, t->name, t->cur_end, FIL_DOS64, (char *)&fs, sizeof(fs)));

    if(status == FS_OK) entry_of(&fs, last_name(t->name), entry);

    return status;
}

fs_status ifs_set_info(ifs_target *t, const fs_time *created, const fs_time *modified, const fs_time *accessed,
                       const uint8_t *attributes)
{
    const ifs_fsd   *f = fsd_of(t->hvpb);
    FILESTATUS_DOS64 fs;

    if(!f || !f->pathinfo) return FS_NOT_FOUND;

    // The attributes it has stay, unless they are given.
    fs_status status = ifs_status(
        f->pathinfo(PI_RETRIEVE, &t->cdfsi, &t->cdfsd, t->name, t->cur_end, FIL_DOS64, (char *)&fs, sizeof(fs)));

    if(status != FS_OK) return status;

    base_memset(&fs.ftCreation, 0, sizeof(fs.ftCreation));
    base_memset(&fs.ftLastWrite, 0, sizeof(fs.ftLastWrite));
    base_memset(&fs.ftLastAccess, 0, sizeof(fs.ftLastAccess));

    if(created) fs.ftCreation = time_out(created);
    if(modified) fs.ftLastWrite = time_out(modified);
    if(accessed) fs.ftLastAccess = time_out(accessed);
    if(attributes) fs.attrFile = *attributes;

    begin();
    return ifs_status(
        f->pathinfo(PI_SET, &t->cdfsi, &t->cdfsd, t->name, t->cur_end, FIL_DOS64, (char *)&fs, sizeof(fs)));
}

fs_status ifs_named(ifs_target *t, char *named, size_t size)
{
    const ifs_fsd *f = fsd_of(t->hvpb);

    if(!f || !f->pathinfo) return FS_NOT_FOUND;

    // An FSD that does not know the disk's case gives the name as it was written, once it is found.
    if(!(f->attribute & FSA_LVL7))
    {
        if(base_strlcpy(named, t->name, size) >= size) return FS_NAME_INVALID;

        FILESTATUS_DOS64 fs;

        return ifs_status(
            f->pathinfo(PI_RETRIEVE, &t->cdfsi, &t->cdfsd, t->name, t->cur_end, FIL_DOS64, (char *)&fs, sizeof(fs)));
    }

    return ifs_status(f->pathinfo(PI_RETRIEVE, &t->cdfsi, &t->cdfsd, t->name, t->cur_end, FIL_CASEPRESERVED, named,
                                  (unsigned short)(size > 0xFFFF ? 0xFFFF : size)));
}

fs_status ifs_chdir(ifs_target *t)
{
    const ifs_fsd *f = fsd_of(t->hvpb);

    if(!f || !f->chdir) return FS_NOT_DIRECTORY;

    return ifs_status(f->chdir(CD_EXPLICIT, &t->cdfsi, &t->cdfsd, t->name, t->cur_end));
}

/** FILE_NON83 when the last name of a path is not an 8.3 one. */
static unsigned short non83(const char *name)
{
    const char *last = last_name(name);
    size_t      base = 0, extension = 0;
    bool        dot = false;

    for(const char *p = last; *p; p++)
    {
        unsigned char c = (unsigned char)*p;

        if(c == '.' && !dot && p != last)
            dot = true;
        else if(c == '.' || c == ' ' || c >= 0x80 || c == '+' || c == ',' || c == ';' || c == '=' || c == '[' ||
                c == ']')
            return FILE_NON83;
        else if(dot)
            extension++;
        else
            base++;
    }

    return base > 8 || extension > 3 || !base ? FILE_NON83 : 0;
}

fs_status ifs_mkdir(ifs_target *t)
{
    const ifs_fsd *f = fsd_of(t->hvpb);

    if(!f || !f->mkdir) return FS_READ_ONLY;

    return ifs_status(f->mkdir(&t->cdfsi, &t->cdfsd, t->name, t->cur_end, NULL, non83(t->name)));
}

fs_status ifs_rmdir(ifs_target *t)
{
    const ifs_fsd *f = fsd_of(t->hvpb);

    if(!f || !f->rmdir) return FS_READ_ONLY;

    return ifs_status(f->rmdir(&t->cdfsi, &t->cdfsd, t->name, t->cur_end));
}

fs_status ifs_delete(ifs_target *t)
{
    const ifs_fsd *f = fsd_of(t->hvpb);

    if(!f || !f->delete_file) return FS_READ_ONLY;

    return ifs_status(f->delete_file(&t->cdfsi, &t->cdfsd, t->name, t->cur_end));
}

fs_status ifs_move(ifs_target *from, ifs_target *to)
{
    const ifs_fsd *f = fsd_of(from->hvpb);

    if(!f || !f->move) return FS_READ_ONLY;

    return ifs_status(
        f->move(&from->cdfsi, &from->cdfsd, from->name, from->cur_end, to->name, to->cur_end, non83(to->name)));
}

fs_status ifs_set_attributes(ifs_target *t, uint8_t attributes)
{
    const ifs_fsd *f    = fsd_of(t->hvpb);
    unsigned short attr = attributes;

    if(!f || !f->fileattribute) return FS_READ_ONLY;

    return ifs_status(f->fileattribute(FA_SET, &t->cdfsi, &t->cdfsd, t->name, t->cur_end, &attr));
}

fs_status ifs_fsctl_path(ifs_target *t, unsigned short function, void *parameters, unsigned long parameters_length,
                         void *data, unsigned long data_length, unsigned long *returned)
{
    const ifs_fsd *f = fsd_of(t->hvpb);
    union argdat   arg;
    unsigned long  parameters_io = parameters_length, data_io = 0;

    if(!f || !f->fsctl) return FS_UNSUPPORTED;

    arg.cd = (struct cd){&t->cdfsi, &t->cdfsd, t->name, t->cur_end};

    fs_status status = ifs_status(f->fsctl(&arg, FSCTL_ARG_CURNAME, function, parameters, parameters_length,
                                           &parameters_io, data, data_length, &data_io));

    if(returned) *returned = data_io;

    return status;
}

fs_status ifs_volume_info(unsigned short hvpb, fs_volume_info *info)
{
    const ifs_fsd *f = fsd_of(hvpb);
    FSINFO_DOS64   fs;

    if(!f || !f->fsinfo) return FS_UNSUPPORTED;

    fs_status status = ifs_status(f->fsinfo(INFO_RETRIEVE, hvpb, (char *)&fs, sizeof(fs), FSIL_DOS64));

    if(status != FS_OK) return status;

    base_memset(info, 0, sizeof(*info));
    base_strlcpy(info->type, fs.szFileSystem, sizeof(info->type));
    base_strlcpy(info->label, fs.szLabel, sizeof(info->label));
    info->serial        = (uint32_t)fs.ulSerial;
    info->cluster_size  = (uint32_t)fs.cbCluster;
    info->clusters      = fs.cClusters;
    info->free_clusters = fs.cClustersAvail;
    return FS_OK;
}

fs_status ifs_set_label(unsigned short hvpb, const char *label)
{
    const ifs_fsd *f = fsd_of(hvpb);
    FSINFO_DOS64   fs;

    if(!f || !f->fsinfo) return FS_READ_ONLY;

    base_memset(&fs, 0, sizeof(fs));
    base_strlcpy(fs.szLabel, label, sizeof(fs.szLabel));
    return ifs_status(f->fsinfo(INFO_SET, hvpb, (char *)&fs, sizeof(fs), FSIL_DOS64));
}

fs_status ifs_flush(unsigned short hvpb)
{
    const ifs_fsd *f = fsd_of(hvpb);
    ifs_vpb       *v = ifs_vpb_get(hvpb);

    if(!f || !f->flushbuf || v->removed) return FS_OK;

    return ifs_status(f->flushbuf(hvpb, FLUSH_RETAIN));
}

void ifs_fsctl_all(unsigned short function, void *parameters, unsigned long length)
{
    for(const ifs_fsd *f = fsds; f; f = f->next)
    {
        union argdat  arg;
        unsigned long io = length, data = 0;

        if(!f->fsctl) continue;

        arg.fsdname.pName = (char *)f->name;
        begin();
        f->fsctl(&arg, FSCTL_ARG_NULL, function, parameters, length, &io, NULL, 0, &data);
    }
}

fs_status ifs_open(ifs_target *t, uint32_t mode, unsigned short open_flag, uint8_t attributes, ifs_file *file,
                   unsigned short *action)
{
    const ifs_fsd *f = fsd_of(t->hvpb);

    base_memset(file, 0, sizeof(*file));

    if(!f || !f->opencreate) return FS_NOT_FOUND;

    file->hvpb         = t->hvpb;
    file->fsi.sfi_mode = mode & (DOS64_OPEN_ACCESS | DOS64_OPEN_SHARE | DOS64_OPEN_NO_INHERIT);
    file->fsi.sfi_hVPB = t->hvpb;

    unsigned short done = 0, gen = 0;
    fs_status      status = ifs_status(f->opencreate(&t->cdfsi, &t->cdfsd, t->name, t->cur_end, &file->fsi, &file->fsd,
                                                     file->fsi.sfi_mode, open_flag, &done, attributes, NULL, &gen));

    if(status == FS_OK) ifs_vpb_get(t->hvpb)->users++;

    if(action) *action = done;

    return status;
}

/// The most an FSD is asked to move in one FS_READ or FS_WRITE: 32 bits' worth, in whole sectors.
#define TRANSFER_MAX 0x80000000ul

fs_status ifs_read(ifs_file *file, void *buffer, size_t length, size_t *done)
{
    const ifs_fsd *f = fsd_of(file->hvpb);

    *done = 0;

    if(!f || !f->read) return FS_UNSUPPORTED;

    while(*done < length)
    {
        unsigned long part  = length - *done > TRANSFER_MAX ? TRANSFER_MAX : (unsigned long)(length - *done);
        unsigned long asked = part;

        begin();

        fs_status status = ifs_status(f->read(&file->fsi, &file->fsd, (char *)buffer + *done, &part, 0));

        *done += part;

        if(status != FS_OK) return status;

        if(part < asked) break;
    }

    return FS_OK;
}

fs_status ifs_write(ifs_file *file, const void *buffer, size_t length, size_t *done)
{
    const ifs_fsd *f = fsd_of(file->hvpb);

    *done = 0;

    if(!f || !f->write) return FS_READ_ONLY;

    do
    {
        unsigned long part  = length - *done > TRANSFER_MAX ? TRANSFER_MAX : (unsigned long)(length - *done);
        unsigned long asked = part;

        begin();

        fs_status status = ifs_status(f->write(&file->fsi, &file->fsd, (char *)buffer + *done, &part, 0));

        *done += part;

        if(status != FS_OK) return status;

        if(part < asked) break;
    } while(*done < length);

    return FS_OK;
}

fs_status ifs_new_size(ifs_file *file, uint64_t size)
{
    const ifs_fsd *f = fsd_of(file->hvpb);

    if(!f || !f->newsizel) return FS_READ_ONLY;

    return ifs_status(f->newsizel(&file->fsi, &file->fsd, size, 0));
}

fs_status ifs_commit(ifs_file *file)
{
    const ifs_fsd *f = fsd_of(file->hvpb);

    if(!f || !f->commit) return FS_OK;

    return ifs_status(f->commit(FS_COMMIT_ONE, 0, &file->fsi, &file->fsd));
}

fs_status ifs_file_info(ifs_file *file, fs_entry *entry)
{
    const ifs_fsd   *f = fsd_of(file->hvpb);
    FILESTATUS_DOS64 fs;

    if(!f || !f->fileinfo) return FS_UNSUPPORTED;

    fs_status status =
        ifs_status(f->fileinfo(FI_RETRIEVE, &file->fsi, &file->fsd, FIL_DOS64, (char *)&fs, sizeof(fs), 0));

    if(status == FS_OK) entry_of(&fs, "", entry);

    return status;
}

fs_status ifs_set_file_times(ifs_file *file, const fs_time *created, const fs_time *modified, const fs_time *accessed)
{
    const ifs_fsd   *f = fsd_of(file->hvpb);
    FILESTATUS_DOS64 fs;

    if(!f || !f->fileinfo) return FS_READ_ONLY;

    fs_status status =
        ifs_status(f->fileinfo(FI_RETRIEVE, &file->fsi, &file->fsd, FIL_DOS64, (char *)&fs, sizeof(fs), 0));

    if(status != FS_OK) return status;

    base_memset(&fs.ftCreation, 0, sizeof(fs.ftCreation));
    base_memset(&fs.ftLastWrite, 0, sizeof(fs.ftLastWrite));
    base_memset(&fs.ftLastAccess, 0, sizeof(fs.ftLastAccess));

    // The entry keeps them, which the FSD writes to the disk again as the file is closed, after it stamps it.
    if(created)
    {
        fs.ftCreation = file->fsi.sfi_ctime = time_out(created);
        file->fsi.sfi_tstamp                = (unsigned char)((file->fsi.sfi_tstamp | ST_PCREAT) & ~ST_SCREAT);
    }

    if(modified)
    {
        fs.ftLastWrite = file->fsi.sfi_mtime = time_out(modified);
        file->fsi.sfi_tstamp                 = (unsigned char)((file->fsi.sfi_tstamp | ST_PWRITE) & ~ST_SWRITE);
    }

    if(accessed)
    {
        fs.ftLastAccess = file->fsi.sfi_atime = time_out(accessed);
        file->fsi.sfi_tstamp                  = (unsigned char)((file->fsi.sfi_tstamp | ST_PREAD) & ~ST_SREAD);
    }

    begin();
    return ifs_status(f->fileinfo(FI_SET, &file->fsi, &file->fsd, FIL_DOS64, (char *)&fs, sizeof(fs), 0));
}

fs_status ifs_file_lock(ifs_file *file, uint64_t start, uint64_t length, bool lock)
{
    const ifs_fsd   *f     = fsd_of(file->hvpb);
    struct filelockl range = {(long long)start, (long long)length};

    if(!f || !f->filelocksl) return FS_UNSUPPORTED;

    return ifs_status(f->filelocksl(&file->fsi, &file->fsd, lock ? NULL : &range, lock ? &range : NULL, 0, 0));
}

fs_status ifs_file_ioctl(ifs_file *file, unsigned short category, unsigned short function, void *parameters,
                         unsigned long parameters_length, void *data, unsigned long data_length,
                         unsigned long *returned)
{
    const ifs_fsd *f             = fsd_of(file->hvpb);
    unsigned long  parameters_io = parameters_length, data_io = 0;

    if(!f || !f->ioctl) return FS_UNSUPPORTED;

    fs_status status = ifs_status(f->ioctl(&file->fsi, &file->fsd, category, function, parameters, parameters_length,
                                           &parameters_io, data, data_length, &data_io));

    if(returned) *returned = data_io;

    return status;
}

void ifs_close(ifs_file *file, unsigned short type)
{
    const ifs_fsd *f = fsd_of(file->hvpb);

    if(f && f->close) f->close(type, 0, &file->fsi, &file->fsd);

    if(type == FS_CL_FORSYS && ifs_vpb_get(file->hvpb) && ifs_vpb_get(file->hvpb)->users)
        ifs_vpb_get(file->hvpb)->users--;
}

bool ifs_remote_shares(const ifs_file *file)
{
    const ifs_fsd *f = ifs_fsd_of(file->hvpb);

    return f && (f->attribute & FSA_REMOTE) && !f->kernel_checks;
}

bool ifs_remote_locks(const ifs_file *file)
{
    const ifs_fsd *f = ifs_fsd_of(file->hvpb);

    return f && (f->attribute & FSA_LOCK) && !f->kernel_checks;
}

bool ifs_tells_locks(const ifs_file *file)
{
    const ifs_fsd *f = ifs_fsd_of(file->hvpb);

    return f && (f->attribute & FSA_LOCK);
}

/** A record big enough for any name, led by its position. */
typedef struct
{
    unsigned long long position;
    FINDBUF_DOS64      record;
} find_record;

static fs_status found(int error, unsigned short count, const find_record *r, fs_entry *entry, uint64_t *position)
{
    fs_status status = ifs_status(error);

    if(status == FS_OK && !count) status = FS_END;

    if(status != FS_OK) return status;

    entry_of(&r->record.fs, r->record.szName, entry);

    if(position) *position = r->position;

    return FS_OK;
}

/** The attributes an FSD is asked for: those given, and names that are not 8.3, which DOS64 always sees. */
static unsigned short search_attributes(unsigned short attributes) { return (unsigned short)(attributes | FILE_NON83); }

fs_status ifs_find_first(ifs_target *t, unsigned short attributes, ifs_search *search, fs_entry *entry,
                         uint64_t *position)
{
    const ifs_fsd *f = fsd_of(t->hvpb);
    find_record    r;
    unsigned short count = 1;

    base_memset(search, 0, sizeof(*search));

    if(!f || !f->findfirst) return FS_NOT_DIRECTORY;

    search->hvpb         = t->hvpb;
    search->fsi.fsi_hVPB = t->hvpb;

    int error = f->findfirst(&t->cdfsi, &t->cdfsd, t->name, t->cur_end, search_attributes(attributes), &search->fsi,
                             &search->fsd, (char *)&r, sizeof(r), &count, FIL_DOS64, FF_GETPOS);

    fs_status status = found(error, count, &r, entry, position);

    // A search that found nothing is still open, until it is closed, as OS/2's are.
    if(status == FS_OK || status == FS_END)
        ifs_vpb_get(t->hvpb)->users++;
    else
        search->hvpb = 0;

    return status;
}

fs_status ifs_find_next(ifs_search *search, fs_entry *entry, uint64_t *position)
{
    const ifs_fsd *f = fsd_of(search->hvpb);
    find_record    r;
    unsigned short count = 1;

    if(!f || !f->findnext) return FS_END;

    int error = f->findnext(&search->fsi, &search->fsd, (char *)&r, sizeof(r), &count, FIL_DOS64, FF_GETPOS);

    return found(error, count, &r, entry, position);
}

fs_status ifs_find_resume(ifs_target *t, unsigned short attributes, uint64_t position, const char *name,
                          ifs_search *search, fs_entry *entry, uint64_t *next_position)
{
    fs_status status = ifs_find_first(t, attributes, search, entry, next_position);

    if(status != FS_OK) return status;

    const ifs_fsd *f = fsd_of(search->hvpb);
    find_record    r;
    unsigned short count = 1;

    if(!f || !f->findfromname) return FS_END;

    int error = f->findfromname(&search->fsi, &search->fsd, (char *)&r, sizeof(r), &count, FIL_DOS64, position,
                                (char *)name, FF_GETPOS);

    return found(error, count, &r, entry, next_position);
}

void ifs_find_close(ifs_search *search)
{
    const ifs_fsd *f = fsd_of(search->hvpb);

    if(!search->hvpb) return;

    if(f && f->findclose) f->findclose(&search->fsi, &search->fsd);

    if(ifs_vpb_get(search->hvpb) && ifs_vpb_get(search->hvpb)->users) ifs_vpb_get(search->hvpb)->users--;

    search->hvpb = 0;
}

void ifs_exit(uint64_t pid)
{
    for(const ifs_fsd *f = fsds; f; f = f->next)
        if(f->exit)
        {
            begin();
            f->exit(0, pid, 0);
        }
}

void ifs_shutdown(void (*commit)(void))
{
    for(const ifs_fsd *f = fsds; f; f = f->next)
        if(f->shutdown) f->shutdown(SD_BEGIN, 0);

    if(commit) commit();

    for(unsigned short h = 1; h <= IFS_VPBS; h++)
        if(vpbs[h - 1].fsd) ifs_flush(h);

    for(const ifs_fsd *f = fsds; f; f = f->next)
        if(f->shutdown) f->shutdown(SD_COMPLETE, 0);
}