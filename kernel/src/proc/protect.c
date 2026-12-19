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
#include <dos64/syscalls.h>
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

/** Finds @p name in @p directory, creating it with @p attributes when @p create and it is not there. */
static fs_status find(fs_volume *v, const fs_entry *directory, const char *name, uint8_t attributes, bool create,
                      fs_entry *out)
{
    fs_status status = fs_lookup(v, directory, name, out);

    if(status == FS_NOT_FOUND && create) status = v->driver->create(v, directory, name, attributes, out);

    return status;
}

/** Reads or writes @p length bytes of a file at @p offset; the entry is looked up again first, for its size. */
static fs_status file_io(fs_volume *v, const fs_entry *directory, const char *name, uint64_t offset, void *buffer,
                         size_t length, bool write)
{
    fs_entry  entry;
    fs_file  *file;
    size_t    done   = 0;
    fs_status status = fs_lookup(v, directory, name, &entry);

    if(status == FS_OK) status = v->driver->file_open(v, &entry, &file);

    if(status != FS_OK) return status;

    status = write ? v->driver->file_write(file, offset, buffer, length, &done)
                   : v->driver->file_read(file, offset, buffer, length, &done);
    v->driver->file_close(file);

    return status == FS_OK && done != length ? FS_IO_ERROR : status;
}

static void now(fs_volume *v, fs_time *time)
{
    base_memset(time, 0, sizeof(*time));

    if(v->device.now) v->device.now(time);
}

/** The Tracker: records where the file's data is before it is deleted. Failing leaves the delete to go on. */
static void track(const dos64_delete_protection *p, fs_volume *v, const fs_entry *victim, const char *path)
{
    fs_entry root, tracker;
    uint8_t *bytes = kmalloc(UNDELETE_RECORD);

    if(!bytes || v->driver->root(v, &root) != FS_OK ||
       find(v, &root, TRACKER_FILE, FS_ATTR_HIDDEN | FS_ATTR_SYSTEM, true, &tracker) != FS_OK)
    {
        kfree(bytes);
        return;
    }

    undelete_header header;
    uint8_t         head[UNDELETE_HEADER];

    if(file_io(v, &root, TRACKER_FILE, 0, head, sizeof(head), false) != FS_OK ||
       !undelete_header_read(head, UNDELETE_TRACKER, &header) || !header.capacity)
    {
        uint64_t bytes_of = v->device.sectors * v->device.sector_size;

        header =
            (undelete_header){UNDELETE_TRACKER, p->entries ? p->entries : undelete_tracker_entries(bytes_of), 0, 0};
    }

    undelete_record *record = kmalloc(sizeof(undelete_record));
    fs_file         *file;

    if(record)
    {
        base_memset(record, 0, sizeof(*record));
        now(v, &record->deleted);
        record->size       = victim->size;
        record->attributes = victim->attributes;
        base_strlcpy(record->path, path + 2, sizeof(record->path));

        // The runs of its data, one more than a record keeps to tell when there are more.
        if(v->driver->file_extents && v->driver->file_open(v, victim, &file) == FS_OK)
        {
            fs_extent runs[UNDELETE_EXTENTS + 1];
            size_t    count = 0;

            if(v->driver->file_extents(file, 0, runs, UNDELETE_EXTENTS + 1, &count) == FS_OK)
            {
                record->more         = count > UNDELETE_EXTENTS;
                record->extent_count = (uint32_t)(record->more ? UNDELETE_EXTENTS : count);
                base_memcpy(record->extents, runs, record->extent_count * sizeof(fs_extent));
            }

            v->driver->file_close(file);
        }

        uint32_t index = header.next % header.capacity;

        undelete_record_write(bytes, record);
        header.next = (index + 1) % header.capacity;
        undelete_header_write(head, &header);

        if(file_io(v, &root, TRACKER_FILE, undelete_record_offset(index), bytes, UNDELETE_RECORD, true) == FS_OK)
            file_io(v, &root, TRACKER_FILE, 0, head, sizeof(head), true);
    }

    kfree(record);
    kfree(bytes);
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

static fs_status control_read(fs_volume *v, const fs_entry *sentry, control *c)
{
    uint8_t head[UNDELETE_HEADER];

    c->records = NULL;
    c->used    = NULL;

    if(file_io(v, sentry, CONTROL_FILE, 0, head, sizeof(head), false) != FS_OK ||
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
        c->used[i] =
            i < c->header.capacity &&
            file_io(v, sentry, CONTROL_FILE, undelete_record_offset(i), bytes, UNDELETE_RECORD, false) == FS_OK &&
            undelete_record_read(bytes, &c->records[i]);

    kfree(bytes);
    return FS_OK;
}

static fs_status control_write_header(fs_volume *v, const fs_entry *sentry, const control *c)
{
    uint8_t head[UNDELETE_HEADER];

    undelete_header_write(head, &c->header);
    return file_io(v, sentry, CONTROL_FILE, 0, head, sizeof(head), true);
}

static fs_status control_write_record(fs_volume *v, const fs_entry *sentry, uint32_t index,
                                      const undelete_record *record)
{
    uint8_t  *bytes = kmalloc(UNDELETE_RECORD);
    fs_status status;

    if(!bytes) return FS_NO_MEMORY;

    if(record)
        undelete_record_write(bytes, record);
    else
        undelete_record_clear(bytes);

    status = file_io(v, sentry, CONTROL_FILE, undelete_record_offset(index), bytes, UNDELETE_RECORD, true);
    kfree(bytes);
    return status;
}

/** Deletes the files \SENTRY keeps that are too old or too many, or all of them; returns how many. */
static uint32_t purge(const dos64_delete_protection *p, fs_volume *v, const fs_entry *sentry, bool all)
{
    control c;

    if(control_read(v, sentry, &c) != FS_OK) return 0;

    uint32_t count = c.header.capacity, purged = 0;
    bool    *gone = kmalloc((count + 1) * sizeof(bool));

    if(gone)
    {
        fs_time  today;
        uint64_t limit = v->device.sectors * v->device.sector_size / 100 * p->percent;

        now(v, &today);

        if(all)
            for(uint32_t i = 0; i < count; i++) gone[i] = c.used[i];
        else
            undelete_choose_purge(c.records, c.used, count, &today, p->days, limit, gone);

        for(uint32_t i = 0; i < count; i++)
        {
            if(!gone[i]) continue;

            fs_entry kept;

            if(fs_lookup(v, sentry, c.records[i].kept, &kept) == FS_OK) v->driver->remove(v, &kept);

            control_write_record(v, sentry, i, NULL);
            purged++;
        }
    }

    kfree(gone);
    control_free(&c);
    return purged;
}

/** The Sentry: moves the file into \SENTRY and records it. FS_OK when it is kept, else the caller deletes it. */
static fs_status keep(const dos64_delete_protection *p, fs_volume *v, const fs_entry *victim, const char *path)
{
    uint64_t limit = v->device.sectors * v->device.sector_size / 100 * p->percent;
    fs_entry root, sentry, renamed;

    if(victim->size > limit || !v->driver->rename) return FS_NO_SPACE;

    fs_status status = v->driver->root(v, &root);

    if(status == FS_OK) status = find(v, &root, SENTRY_DIR, FS_ATTR_DIRECTORY | FS_ATTR_HIDDEN, true, &sentry);

    if(status != FS_OK) return status;

    control c;

    if((status = control_read(v, &sentry, &c)) != FS_OK) return status;

    // The first free record, or a new one.
    uint32_t index = 0;

    while(index < c.header.capacity && c.used[index]) index++;

    if(index == SENTRY_RECORDS)
    {
        control_free(&c);
        return FS_NO_SPACE;
    }

    fs_entry         control_entry;
    undelete_record *record = &c.records[index];

    base_memset(record, 0, sizeof(*record));
    base_snprintf(record->kept, sizeof(record->kept), "D%07X.DEL", c.header.serial & 0xFFFFFFF);

    if((status = find(v, &sentry, CONTROL_FILE, FS_ATTR_HIDDEN | FS_ATTR_SYSTEM, true, &control_entry)) == FS_OK)
        status = v->driver->rename(v, victim, &sentry, record->kept, &renamed);

    if(status == FS_OK)
    {
        now(v, &record->deleted);
        record->size       = victim->size;
        record->attributes = victim->attributes;
        base_strlcpy(record->path, path + 2, sizeof(record->path));

        if(index == c.header.capacity) c.header.capacity++;

        c.header.serial++;

        if(control_write_record(v, &sentry, index, record) == FS_OK) control_write_header(v, &sentry, &c);
    }

    control_free(&c);

    if(status == FS_OK) purge(p, v, &sentry, false);

    return status;
}

/** Whether @p path is one of the protection's own files, which are deleted as any other file is. */
static bool own_file(const char *path)
{
    const char *name = path + 2;

    return !base_strncasecmp(name, "\\" SENTRY_DIR "\\", sizeof(SENTRY_DIR) + 1) ||
           !base_strcasecmp(name, "\\" TRACKER_FILE);
}

fs_status protect_remove(int index, fs_volume *volume, const fs_entry *victim, const char *path)
{
    const dos64_delete_protection *p = index >= 0 && index < DRIVE_COUNT ? &drives[index] : NULL;

    if(p && p->mode != DOS64_PROTECT_NONE && !own_file(path))
    {
        const char *name = base_strrchr(path, '\\');

        name = name ? name + 1 : path;

        if(p->mode == DOS64_PROTECT_SENTRY && undelete_wanted(p->patterns, name) &&
           keep(p, volume, victim, path) == FS_OK)
            return FS_OK;

        if(p->mode == DOS64_PROTECT_TRACKER) track(p, volume, victim, path);
    }

    return volume->driver->remove(volume, victim);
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
    uint64_t   drive = SYSCALL_ARG0(frame);
    fs_volume *v;
    fs_entry   root, sentry;

    if(drive < 1 || drive > DRIVE_COUNT) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    fs_status status = vfs_volume((int)drive - 1, &v);

    if(status != FS_OK) return syscall_fs_error(status);

    if(v->driver->root(v, &root) != FS_OK || fs_lookup(v, &root, SENTRY_DIR, &sentry) != FS_OK) return 0;

    return purge(&drives[drive - 1], v, &sentry, true);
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