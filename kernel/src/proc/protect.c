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
 * @file protect.c
 * @brief Delete protection (D198): the Delete Tracker and the Delete Sentry of each drive.
 *
 * UNDELETE and MIRROR set each drive's protection. With the Tracker, deleting a file first records in \PCTRACKR.DEL,
 * a ring of records, its path, size, date and the runs of sectors its data was in, so that UNDELETE finds a fragmented
 * file's data again. With the Sentry, a file the patterns name is not deleted but moved into the hidden \SENTRY
 * directory under a name of its own, and \SENTRY\CONTROL.FIL records where it was; the files kept longer than the days
 * set are purged, and then the oldest until those kept take at most the percentage of the drive set. A file larger
 * than that is deleted. lib/undelete has the files' formats, which UNDELETE reads.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <ioctl.h>
#include <undelete/undelete.h>

#include "core/syscall.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "proc/protect.h"

#define TRACKER_FILE    "PCTRACKR.DEL"
#define SENTRY_DIR      "SENTRY"
#define CONTROL_FILE    "CONTROL.FIL"
#define SENTRY_RECORDS  4096  ///< Files \SENTRY keeps at most.
#define DEFAULT_DAYS    7
#define DEFAULT_PERCENT 20

static dos64_delete_protection drives[DRIVE_COUNT];

/** A name for the FSD of drive @p drive's volume: "X:" and @p path. */
static fs_status target_of(int drive, const char *path, ifs_target *t)
{
    char name[FS_PATH_MAX];

    name[0] = (char)('A' + drive);
    name[1] = ':';
    base_strlcpy(name + 2, path, sizeof(name) - 2);
    return vfs_target_canonical(name, t);
}

/** Makes the file @p path of drive @p drive, with @p attributes, when it is not there. */
static fs_status make_file(int drive, const char *path, uint8_t attributes, ifs_target *t)
{
    ifs_file  file;
    fs_status status = target_of(drive, path, t);

    if(status == FS_OK)
        status = ifs_open(t, DOS64_OPEN_READ_WRITE, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_CREATE_IF_NEW, attributes,
                          &file, NULL);

    if(status == FS_OK)
    {
        ifs_close(&file, FS_CL_FORSYS);
        vfs_release(file.hvpb);
    }

    return status;
}

/** Reads or writes @p length bytes of the file @p path of drive @p drive at @p offset. */
static fs_status file_io(int drive, const char *path, uint64_t offset, void *buffer, size_t length, bool write)
{
    ifs_target *t = kmalloc(sizeof(*t));
    ifs_file    file;
    size_t      done   = 0;
    fs_status   status = t ? target_of(drive, path, t) : FS_NO_MEMORY;

    if(status == FS_OK)
        status = ifs_open(t, write ? DOS64_OPEN_READ_WRITE : DOS64_OPEN_READ,
                          OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, NULL);

    kfree(t);

    if(status != FS_OK) return status;

    file.fsi.sfi_positionl = (long long)offset;
    status                 = write ? ifs_write(&file, buffer, length, &done) : ifs_read(&file, buffer, length, &done);
    ifs_close(&file, FS_CL_FORSYS);
    vfs_release(file.hvpb);

    return status == FS_OK && done != length ? FS_IO_ERROR : status;
}

static void now(fs_time *time)
{
    dos64_date_time clock;

    base_memset(time, 0, sizeof(*time));

    if(dos64k_date_time(&clock))
        *time = (fs_time){clock.year, clock.month, clock.day, clock.hour, clock.minute, clock.second, 0};
}

/** The bytes of a target's volume. */
static uint64_t volume_bytes(const ifs_target *t)
{
    ifs_vpb *v = ifs_vpb_get(t->hvpb);

    return v ? v->fsi.vpi_totsec * v->fsi.vpi_bsize : 0;
}

#define TRACKER_PATH "\\" TRACKER_FILE
#define SENTRY_PATH  "\\" SENTRY_DIR
#define CONTROL_PATH "\\" SENTRY_DIR "\\" CONTROL_FILE

/** The Tracker: records where the file's data is before it is deleted. Failing leaves the delete to go on. */
static void track(const dos64_delete_protection *p, ifs_target *victim_target, const fs_entry *victim, const char *path)
{
    int         drive = victim_target->drive;
    ifs_target *t     = kmalloc(sizeof(*t));
    uint8_t    *bytes = kmalloc(UNDELETE_RECORD);

    if(!t || !bytes || make_file(drive, TRACKER_PATH, FS_ATTR_HIDDEN | FS_ATTR_SYSTEM, t) != FS_OK)
    {
        kfree(t);
        kfree(bytes);
        return;
    }

    undelete_header header;
    uint8_t         head[UNDELETE_HEADER];

    if(file_io(drive, TRACKER_PATH, 0, head, sizeof(head), false) != FS_OK ||
       !undelete_header_read(head, UNDELETE_TRACKER, &header) || !header.capacity)
        header = (undelete_header){
            UNDELETE_TRACKER, p->entries ? p->entries : undelete_tracker_entries(volume_bytes(victim_target)), 0, 0};

    undelete_record *record = kmalloc(sizeof(undelete_record));
    ifs_file         file;

    if(record)
    {
        base_memset(record, 0, sizeof(*record));
        now(&record->deleted);
        record->size       = victim->size;
        record->attributes = victim->attributes;
        base_strlcpy(record->path, path + 2, sizeof(record->path));

        // The runs of its data, one more than a record keeps to tell when there are more.
        if(ifs_open(victim_target, DOS64_OPEN_READ, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file,
                    NULL) == FS_OK)
        {
            dos64_extent  runs[UNDELETE_EXTENTS + 1];
            uint64_t      first = 0;
            unsigned long got   = 0;

            if(ifs_file_ioctl(&file, IOCTL_CAT_DOS64, DOS64_IOCTL_FILE_EXTENTS, &first, sizeof(first), runs,
                              sizeof(runs), &got) == FS_OK)
            {
                size_t count = got / sizeof(dos64_extent);

                record->more         = count > UNDELETE_EXTENTS;
                record->extent_count = (uint32_t)(record->more ? UNDELETE_EXTENTS : count);

                for(uint32_t i = 0; i < record->extent_count; i++)
                    record->extents[i] = (fs_extent){runs[i].sector, runs[i].count};
            }

            ifs_close(&file, FS_CL_FORSYS);
            vfs_release(file.hvpb);
        }

        uint32_t index = header.next % header.capacity;

        undelete_record_write(bytes, record);
        header.next = (index + 1) % header.capacity;
        undelete_header_write(head, &header);

        if(file_io(drive, TRACKER_PATH, undelete_record_offset(index), bytes, UNDELETE_RECORD, true) == FS_OK)
            file_io(drive, TRACKER_PATH, 0, head, sizeof(head), true);
    }

    kfree(record);
    kfree(bytes);
    kfree(t);
}

/** The records of \SENTRY\CONTROL.FIL, read whole. */
typedef struct
{
    undelete_header  header;
    undelete_record *records;
    bool            *used;
} control;

static void control_free(control *c)
{
    kfree(c->records);
    kfree(c->used);
}

static fs_status control_read(int drive, control *c)
{
    uint8_t head[UNDELETE_HEADER];

    c->records = NULL;
    c->used    = NULL;

    if(file_io(drive, CONTROL_PATH, 0, head, sizeof(head), false) != FS_OK ||
       !undelete_header_read(head, UNDELETE_SENTRY, &c->header) || c->header.capacity > SENTRY_RECORDS)
        c->header = (undelete_header){UNDELETE_SENTRY, 0, 0, 1};

    uint32_t slots = c->header.capacity + 1;
    uint8_t *bytes = kmalloc(UNDELETE_RECORD);

    c->records = kmalloc(slots * sizeof(undelete_record));
    c->used    = kmalloc(slots * sizeof(bool));

    if(!bytes || !c->records || !c->used)
    {
        kfree(bytes);
        control_free(c);
        return FS_NO_MEMORY;
    }

    for(uint32_t i = 0; i < slots; i++)
        c->used[i] = i < c->header.capacity &&
                     file_io(drive, CONTROL_PATH, undelete_record_offset(i), bytes, UNDELETE_RECORD, false) == FS_OK &&
                     undelete_record_read(bytes, &c->records[i]);

    kfree(bytes);
    return FS_OK;
}

static fs_status control_write_header(int drive, const control *c)
{
    uint8_t head[UNDELETE_HEADER];

    undelete_header_write(head, &c->header);
    return file_io(drive, CONTROL_PATH, 0, head, sizeof(head), true);
}

static fs_status control_write_record(int drive, uint32_t index, const undelete_record *record)
{
    uint8_t  *bytes = kmalloc(UNDELETE_RECORD);
    fs_status status;

    if(!bytes) return FS_NO_MEMORY;

    if(record)
        undelete_record_write(bytes, record);
    else
        undelete_record_clear(bytes);

    status = file_io(drive, CONTROL_PATH, undelete_record_offset(index), bytes, UNDELETE_RECORD, true);
    kfree(bytes);
    return status;
}

/** Deletes the files \SENTRY keeps that are too old or too many, or all of them; returns how many. */
static uint32_t purge(const dos64_delete_protection *p, int drive, uint64_t bytes_of, bool all)
{
    control c;

    if(control_read(drive, &c) != FS_OK) return 0;

    uint32_t    count = c.header.capacity, purged = 0;
    bool       *gone = kmalloc((count + 1) * sizeof(bool));
    ifs_target *t    = kmalloc(sizeof(*t));

    if(gone && t)
    {
        fs_time  today;
        uint64_t limit = bytes_of / 100 * p->percent;

        now(&today);

        if(all)
            for(uint32_t i = 0; i < count; i++) gone[i] = c.used[i];
        else
            undelete_choose_purge(c.records, c.used, count, &today, p->days, limit, gone);

        for(uint32_t i = 0; i < count; i++)
        {
            char kept[FS_PATH_MAX];

            if(!gone[i]) continue;

            base_snprintf(kept, sizeof(kept), SENTRY_PATH "\\%s", c.records[i].kept);

            if(target_of(drive, kept, t) == FS_OK) ifs_delete(t);

            control_write_record(drive, i, NULL);
            purged++;
        }
    }

    kfree(t);
    kfree(gone);
    control_free(&c);
    return purged;
}

/** The Sentry: moves the file into \SENTRY and records it. FS_OK when it is kept, else the caller deletes it. */
static fs_status keep(const dos64_delete_protection *p, ifs_target *victim_target, const fs_entry *victim,
                      const char *path)
{
    int         drive    = victim_target->drive;
    uint64_t    bytes_of = volume_bytes(victim_target);
    uint64_t    limit    = bytes_of / 100 * p->percent;
    ifs_target *t        = kmalloc(sizeof(*t));
    fs_entry   *e        = kmalloc(sizeof(*e));
    fs_status   status   = t && e ? FS_OK : FS_NO_MEMORY;

    if(status == FS_OK && victim->size > limit) status = FS_NO_SPACE;

    // \SENTRY, hidden, made when it is not there.
    if(status == FS_OK) status = target_of(drive, SENTRY_PATH, t);

    if(status == FS_OK && ifs_info(t, e) == FS_NOT_FOUND && (status = ifs_mkdir(t)) == FS_OK)
        ifs_set_attributes(t, FS_ATTR_HIDDEN);

    control c;

    if(status == FS_OK) status = control_read(drive, &c);

    if(status != FS_OK)
    {
        kfree(t);
        kfree(e);
        return status;
    }

    // The first free record, or a new one.
    uint32_t index = 0;

    while(index < c.header.capacity && c.used[index]) index++;

    if(index == SENTRY_RECORDS)
    {
        control_free(&c);
        kfree(t);
        kfree(e);
        return FS_NO_SPACE;
    }

    undelete_record *record = &c.records[index];
    char             kept[FS_PATH_MAX];

    base_memset(record, 0, sizeof(*record));
    base_snprintf(record->kept, sizeof(record->kept), "D%07X.DEL", c.header.serial & 0xFFFFFFF);
    base_snprintf(kept, sizeof(kept), SENTRY_PATH "\\%s", record->kept);

    if((status = make_file(drive, CONTROL_PATH, FS_ATTR_HIDDEN | FS_ATTR_SYSTEM, t)) == FS_OK &&
       (status = target_of(drive, kept, t)) == FS_OK)
        status = ifs_move(victim_target, t);

    if(status == FS_OK)
    {
        now(&record->deleted);
        record->size       = victim->size;
        record->attributes = victim->attributes;
        base_strlcpy(record->path, path + 2, sizeof(record->path));

        if(index == c.header.capacity) c.header.capacity++;

        c.header.serial++;

        if(control_write_record(drive, index, record) == FS_OK) control_write_header(drive, &c);
    }

    control_free(&c);
    kfree(t);
    kfree(e);

    if(status == FS_OK) purge(p, drive, bytes_of, false);

    return status;
}

/** Whether @p path is one of the protection's own files, which are deleted as any other file is. */
static bool own_file(const char *path)
{
    const char *name = path + 2;

    return !base_strncasecmp(name, "\\" SENTRY_DIR "\\", sizeof(SENTRY_DIR) + 1) ||
           !base_strcasecmp(name, "\\" TRACKER_FILE);
}

fs_status protect_remove(int index, ifs_target *target, const fs_entry *victim, const char *path)
{
    const dos64_delete_protection *p = index >= 0 && index < DRIVE_COUNT ? &drives[index] : NULL;

    if(p && p->mode != DOS64_PROTECT_NONE && !own_file(path))
    {
        const char *name = base_strrchr(path, '\\');

        name = name ? name + 1 : path;

        if(p->mode == DOS64_PROTECT_SENTRY && undelete_wanted(p->patterns, name) &&
           keep(p, target, victim, path) == FS_OK)
            return FS_OK;

        if(p->mode == DOS64_PROTECT_TRACKER) track(p, target, victim, path);
    }

    return ifs_delete(target);
}

static int64_t sys_set_protection(syscall_frame *frame)
{
    uint64_t                drive = SYSCALL_ARG0(frame);
    dos64_delete_protection wanted;
    int64_t                 status;

    if(drive < 1 || drive > DRIVE_COUNT) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    if((status = user_read(&wanted, (const void *)SYSCALL_ARG1(frame), sizeof(wanted))) < 0) return status;

    if(wanted.mode > DOS64_PROTECT_SENTRY || wanted.percent > 100) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    wanted.patterns[sizeof(wanted.patterns) - 1] = '\0';

    if(wanted.mode == DOS64_PROTECT_SENTRY)
    {
        if(!wanted.percent) wanted.percent = DEFAULT_PERCENT;

        if(!wanted.patterns[0]) base_strlcpy(wanted.patterns, "*.*", sizeof(wanted.patterns));
    }

    drives[drive - 1] = wanted;
    return 0;
}

static int64_t sys_get_protection(syscall_frame *frame)
{
    uint64_t drive = SYSCALL_ARG0(frame);

    if(drive < 1 || drive > DRIVE_COUNT) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    return user_write((void *)SYSCALL_ARG1(frame), &drives[drive - 1], sizeof(drives[0]));
}

static int64_t sys_purge_sentry(syscall_frame *frame)
{
    uint64_t    drive = SYSCALL_ARG0(frame);
    ifs_target *t;
    fs_entry   *e;

    if(drive < 1 || drive > DRIVE_COUNT) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    unsigned short hvpb;
    fs_status      status = vfs_volume((int)drive - 1, &hvpb);

    if(status != FS_OK) return syscall_fs_error(status);

    t = kmalloc(sizeof(*t));
    e = kmalloc(sizeof(*e));

    bool     there = t && e && target_of((int)drive - 1, SENTRY_PATH, t) == FS_OK && ifs_info(t, e) == FS_OK;
    uint64_t bytes = there ? volume_bytes(t) : 0;

    kfree(t);
    kfree(e);

    return there ? purge(&drives[drive - 1], (int)drive - 1, bytes, true) : 0;
}

void protect_syscalls_init(void)
{
    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        drives[i].days    = DEFAULT_DAYS;
        drives[i].percent = DEFAULT_PERCENT;
        base_strlcpy(drives[i].patterns, "*.*", sizeof(drives[i].patterns));
    }

    syscall_register(DOS64_SYS_SET_PROTECTION, sys_set_protection);
    syscall_register(DOS64_SYS_GET_PROTECTION, sys_get_protection);
    syscall_register(DOS64_SYS_PURGE_SENTRY, sys_purge_sentry);
}