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
 * @file vfs.c
 * @brief The virtual filesystem: drives, their mounted volumes and current directories.
 */

#include <base/format.h>
#include <base/string.h>

#include "block/bcache.h"
#include "console/con.h"
#include "core/clock.h"
#include "core/log.h"
#include "dev/rtc.h"
#include "fs/drives.h"
#include "fs/security.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "proc/critical.h"
#include "proc/hooks.h"

#define IDENTITY_BYTES 90  ///< The boot sector's jump, OEM name, BPB, serial number and label.

typedef struct
{
    fs_volume    *volume;
    block_device *device;      ///< What the volume was mounted on.
    uint32_t      generation;  ///< Media generation at mount.
    uint32_t      users;       ///< Open files on the volume.
    char          directory[FS_PATH_MAX];
    uint64_t      locked_by;   ///< The process that locked the volume, or 0.
    bool          identified;  ///< A diskette's volume, with its boot sector's identity kept.
    uint8_t       identity[IDENTITY_BYTES];
} mounted_drive;

/** A volume whose media went away while files were open on it; it is freed when they are closed. */
typedef struct retired
{
    fs_volume      *volume;
    uint32_t        users;
    struct retired *next;
} retired;

static retired *retired_volumes;

static const fs_driver *const drivers[] = {&fs_fat_driver, &fs_exfat_driver, &fs_iso9660_driver, NULL};

static mounted_drive       mounts[DRIVE_COUNT];
static int                 current_drive;
static const nls_codepage *codepage;  ///< The active code page, for short names; NULL until CHCP or COUNTRY sets one.

static int floppy_letter = -1;  ///< Of A: and B: on one floppy drive, the one used last.

/** ASSIGN's drives (D177): each letter's requests go to drive assigned[letter] - 1, or to itself when 0. */
static int8_t assigned[DRIVE_COUNT];

/** JOIN's drives (D178): a drive's root is directory joined[drive].path of drive joined[drive].host - 1. */
static struct
{
    int8_t host;  ///< 0 when the drive is not joined.
    char   path[FS_PATH_MAX];
} joined[DRIVE_COUNT];

static const nls_codepage *active_codepage(void) { return codepage ? codepage : nls_codepage_find(437); }

/**
 * Why the last sector read or write a filesystem asked for failed. The filesystems tell only FS_IO_ERROR; the system
 * call that returns it gives the program the error this says, as DOS's critical errors did.
 */
static block_status io_failure = BLOCK_ERROR;

static bool device_done(block_status status)
{
    if(status != BLOCK_OK) io_failure = status;

    return status == BLOCK_OK;
}

static bool device_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{ return device_done(bcache_read(context, sector, count, buffer)); }

static bool device_write(void *context, uint64_t sector, uint32_t count, const void *buffer)
{ return device_done(bcache_write(context, sector, count, buffer)); }

void vfs_io_forget(void) { io_failure = BLOCK_ERROR; }

uint16_t vfs_io_error(void)
{
    uint16_t error = block_status_error(io_failure);

    io_failure = BLOCK_ERROR;

    return error;
}

static void device_now(fs_time *time)
{
    rtc_time now;

    base_memset(time, 0, sizeof(*time));
    clock_local(&now, NULL);

    *time = (fs_time){now.year, now.month, now.day, now.hour, now.minute, now.second, 0};
}

static void unmount(mounted_drive *m)
{
    if(m->volume)
    {
        if(m->volume->driver->flush) m->volume->driver->flush(m->volume);

        fs_unmount(m->volume);
    }

    m->volume = NULL;
}

/** Lets a drive's volume go, as its media did: open files keep it, without reaching the disk, until they are closed. */
static void retire(mounted_drive *m)
{
    retired *r = m->users ? kmalloc(sizeof(*r)) : NULL;

    if(r)
    {
        *r              = (retired){m->volume, m->users, retired_volumes};
        retired_volumes = r;
        m->volume       = NULL;
        m->users        = 0;
    }
    else
        unmount(m);

    base_strlcpy(m->directory, "\\", sizeof(m->directory));
}

void vfs_init(void)
{
    for(int i = 0; i < DRIVE_COUNT; i++) base_strlcpy(mounts[i].directory, "\\", sizeof(mounts[i].directory));

    current_drive = drives_boot() >= 0 ? drives_boot() : 2;
}

static const char *directory_of(void *context, int drive)
{
    (void)context;

    return mounts[drive].directory;
}

/** Reads the identity of the diskette in the drive: its boot sector's start, without the labels. */
static bool identify(block_device *device, uint8_t identity[IDENTITY_BYTES])
{
    uint8_t *sector = kmalloc(device->sector_size);
    bool     read   = sector && bcache_read(device, 0, 1, sector) == BLOCK_OK;

    if(read)
    {
        base_memcpy(identity, sector, IDENTITY_BYTES);

        // LABEL changes the boot sector's copy of the label, of FAT12 and FAT16 or of FAT32, not the disk.
        base_memset(identity + 43, 0, 11);
        base_memset(identity + 71, 0, 11);
    }

    kfree(sector);
    return read;
}

/**
 * True when the diskette in the drive is the one @p m's volume was mounted from, as DOS 4 and later told by the
 * volume serial number: its volume stays, open files and all, when it was taken out and put back, as one floppy
 * drive for A: and B: needs.
 */
static bool same_diskette(const mounted_drive *m, block_device *device)
{
    uint8_t identity[IDENTITY_BYTES];

    return m->identified && identify(device, identity) && !base_memcmp(identity, m->identity, IDENTITY_BYTES);
}

/**
 * With one floppy drive for A: and B:, going from one letter to the other asks for the other letter's diskette, as
 * DOS did, when @p ask; each letter keeps its volume, which the diskette's identity checks when it is back.
 */
static void switch_floppy_letter(int index, const drive *d, bool ask)
{
    int other = index == 0 ? 1 : index == 1 ? 0 : -1;

    if(other < 0 || !drives_get(other) || drives_get(other)->device != d->device) return;

    // What was written to the other letter's diskette goes to it before it is taken out.
    if(floppy_letter == other) bcache_flush(d->device);

    if(floppy_letter == other && ask)
    {
        char line[96];

        klog("vfs", "asking for the diskette of %c:", 'A' + index);

        // A program, as a full-screen one, may ask for it itself (DOS64_HOOK_FLOPPY); else the kernel does.
        if(!hooks_floppy(index, other))
        {
            base_snprintf(line, sizeof(line), "\r\nInsert diskette for drive %c: and press any key when ready\r\n",
                          'A' + index);
            con_print(line);
            con_read_char(false, false, false);
        }

        // The diskette is looked at again before it is used.
        d->device->media_checked = 0;
    }

    floppy_letter = index;
}

bool vfs_single_floppy(void)
{
    const drive *a = drives_get(0), *b = drives_get(1);

    return a && b && a->device == b->device;
}

int vfs_floppy_letter(void) { return vfs_single_floppy() ? floppy_letter : -1; }

bool vfs_set_floppy_letter(int index)
{
    const drive *d = index == 0 || index == 1 ? drives_get(index) : NULL;

    if(!vfs_single_floppy() || !d) return false;

    // The program asked for the diskette itself: the drive becomes the letter without asking again.
    if(floppy_letter != index)
    {
        switch_floppy_letter(index, d, false);
        d->device->media_checked = 0;
    }

    return true;
}

fs_status vfs_volume(int index, fs_volume **volume)
{
    const drive *d = drives_get(index);

    // A disk that went away while DOS64 ran, as a USB disk pulled out or one whose link failed, keeps its letter for
    // DOS's "Not ready reading drive C": Retry finds it once it is back, where "File not found" said its files were
    // gone (D249).
    if(!d && drives_lost(index))
    {
        critical_note(index, NULL, false, 0);
        return FS_NOT_READY;
    }

    if(!d) return FS_NOT_FOUND;

    // A SUBST drive's files are its host's.
    if(d->kind == DRIVE_SUBST) return vfs_volume(d->host, volume);

    // A network drive's volume is made when the share is connected, and stays until it is disconnected.
    if(d->kind == DRIVE_NETWORK)
    {
        if(!mounts[index].volume) return FS_NOT_READY;

        *volume = mounts[index].volume;
        return FS_OK;
    }

    mounted_drive *m    = &mounts[index];
    block_device  *disk = d->device;

    // A locked volume is the locking program's, through its sectors alone.
    if(m->locked_by) return FS_LOCKED;

    // A secured partition is closed until its disk's Master Key is given (D242).
    if(security_closed(d->device)) return FS_LOCKED;

    while(disk->parent) disk = disk->parent;

    if(d->kind == DRIVE_FLOPPY) switch_floppy_letter(index, d, true);

    // Removable media is checked first; a changed one is mounted afresh.
    if(disk->removable)
    {
        block_check_media(disk);

        // Open files keep the old volume, which no longer reaches the disk; it goes when they are closed. A diskette
        // taken out and put back keeps its volume.
        if(m->volume && (m->device != d->device || m->generation != disk->generation || !disk->media_present))
        {
            if(m->device == d->device && disk->media_present && same_diskette(m, d->device))
                m->generation = disk->generation;
            else
                retire(m);
        }

        // DOS's "Not ready reading drive A", for the critical-error handler.
        if(!disk->media_present)
        {
            critical_note(index, NULL, false, 0);
            return FS_NOT_READY;
        }
    }

    if(!m->volume)
    {
        fs_device device = {.sector_size = d->device->sector_size,
                            .sectors     = d->device->sectors,
                            .read_only   = d->device->read_only,
                            .read        = device_read,
                            .write       = device_write,
                            .context     = d->device,
                            .allocate    = kmalloc,
                            .free        = kfree,
                            .codepage    = active_codepage(),
                            .now         = device_now};

        fs_status status = fs_mount(&device, drivers, &m->volume);

        if(status != FS_OK)
        {
            // A boot sector that cannot be read is DOS's "Not ready reading drive A", or its "General failure".
            if(status == FS_IO_ERROR) critical_note(index, NULL, false, 0);

            m->volume = NULL;
            return status;
        }

        m->device     = d->device;
        m->generation = disk->generation;
        m->identified = d->kind == DRIVE_FLOPPY && identify(d->device, m->identity);
    }

    *volume = m->volume;

    return FS_OK;
}

/** Writes @p path ("\\DIR") of drive @p index anew for the new code page; the root when it is no longer there. */
static void recode_directory(int index, const nls_codepage *from, const char *path, char *out, size_t size)
{
    fs_volume *volume = mounts[index].volume;

    if(!base_strcmp(path, "\\") || !volume || fs_walk_recode(volume, from, path, out, size) != FS_OK)
    {
        if(base_strcmp(path, "\\") && volume) klog("vfs", "%c:%s is not found in the new code page", 'A' + index, path);

        base_strlcpy(out, volume ? "\\" : path, size);
    }
}

/** The part of @p path below the first @p skip names: "\\SUB" for "\\DIR\\SUB" and 1. */
static const char *below(const char *path, int skip)
{
    for(; skip > 0 && *path; skip--)
    {
        path++;

        while(*path && *path != '\\') path++;
    }

    return *path ? path : "\\";
}

static int depth(const char *directory);

void vfs_set_codepage(const nls_codepage *new_codepage)
{
    const nls_codepage *from = active_codepage();

    if(!new_codepage) new_codepage = nls_codepage_find(437);

    if(new_codepage == from) return;

    codepage = new_codepage;

    // Short names are bytes on disk: the volumes read them in the new code page from now on, as DOS did.
    for(int i = 0; i < DRIVE_COUNT; i++)
        if(mounts[i].volume) fs_set_codepage(mounts[i].volume, new_codepage);

    for(retired *r = retired_volumes; r; r = r->next) fs_set_codepage(r->volume, new_codepage);

    // The directories kept as text: a name given by its short name's bytes takes the characters they have now.
    char path[FS_PATH_MAX];

    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        const drive *d = drives_get(i);

        if(!d || d->kind == DRIVE_SUBST) continue;

        recode_directory(i, from, mounts[i].directory, path, sizeof(path));
        base_strlcpy(mounts[i].directory, path, sizeof(mounts[i].directory));
    }

    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        const drive *d = drives_get(i);

        if(!d || d->kind != DRIVE_SUBST) continue;

        // The drive's current directory is below its own directory on the host: both are written anew together.
        char full[FS_PATH_MAX], root[FS_PATH_MAX];
        int  names = depth(d->path);

        base_strlcpy(full, d->path, sizeof(full));

        if(base_strcmp(mounts[i].directory, "\\"))
            base_strlcat(full, !base_strcmp(d->path, "\\") ? mounts[i].directory + 1 : mounts[i].directory,
                         sizeof(full));

        recode_directory(d->host, from, d->path, root, sizeof(root));
        recode_directory(d->host, from, full, path, sizeof(path));

        drives_subst_move(i, root);
        base_strlcpy(mounts[i].directory, depth(path) >= names ? below(path, names) : "\\",
                     sizeof(mounts[i].directory));
    }
}

fs_status vfs_lock(int index, uint64_t owner)
{
    const drive *d = drives_get(index);

    if(!d || d->kind == DRIVE_SUBST || vfs_joined(index)) return FS_NOT_FOUND;

    // A share has no sectors to reach.
    if(d->kind == DRIVE_NETWORK) return FS_UNSUPPORTED;

    // SUBST drives on the volume, and drives joined to it, would reach it while it changes.
    for(int i = 0; i < DRIVE_COUNT; i++)
        if((drives_get(i) && drives_get(i)->kind == DRIVE_SUBST && drives_get(i)->host == index) ||
           joined[i].host == index + 1)
            return FS_LOCKED;

    mounted_drive *m = &mounts[index];

    if(m->locked_by) return m->locked_by == owner ? FS_OK : FS_LOCKED;

    // Files open on it would be written to a volume that is changing under them.
    if(m->users) return FS_LOCKED;

    // The program that locks B: on A:'s drive asks for its diskette itself, as with DOS's IOCTL 440Fh.
    if(d->kind == DRIVE_FLOPPY) switch_floppy_letter(index, d, false);

    unmount(m);
    bcache_flush(d->device);
    base_strlcpy(m->directory, "\\", sizeof(m->directory));
    m->locked_by = owner;
    return FS_OK;
}

fs_status vfs_unlock(int index, uint64_t owner)
{
    if(index < 0 || index >= DRIVE_COUNT || !drives_get(index)) return FS_NOT_FOUND;

    mounted_drive *m = &mounts[index];

    if(m->locked_by != owner) return FS_LOCKED;

    // What the program wrote is on the disk, and the volume is mounted afresh when next used.
    if(drives_get(index)->device) bcache_flush(drives_get(index)->device);
    m->locked_by = 0;
    return FS_OK;
}

static bool on_disk(const drive *d, const block_device *disk)
{ return d && d->kind != DRIVE_SUBST && d->device && (d->device == disk || d->device->parent == disk); }

fs_status vfs_remove_disk(block_device *disk)
{
    // All or nothing: a volume in use keeps the whole disk.
    for(int i = 0; i < DRIVE_COUNT; i++)
        if(on_disk(drives_get(i), disk) && (mounts[i].users || mounts[i].locked_by)) return FS_LOCKED;

    for(int i = 0; i < DRIVE_COUNT; i++)
        if(on_disk(drives_get(i), disk))
        {
            unmount(&mounts[i]);
            bcache_flush(drives_get(i)->device);
        }

    bcache_flush(disk);
    return FS_OK;
}

bool vfs_locked_by(int index, uint64_t owner)
{ return index >= 0 && index < DRIVE_COUNT && owner && mounts[index].locked_by == owner; }

void vfs_flush_all(void)
{
    for(int i = 0; i < DRIVE_COUNT; i++)
        if(mounts[i].volume && mounts[i].volume->driver->flush) mounts[i].volume->driver->flush(mounts[i].volume);

    for(retired *r = retired_volumes; r; r = r->next)
        if(r->volume->driver->flush) r->volume->driver->flush(r->volume);
}

void vfs_process_ended(uint64_t owner)
{
    for(int i = 0; i < DRIVE_COUNT; i++)
        if(mounts[i].locked_by == owner) vfs_unlock(i, owner);
}

void vfs_hold(fs_volume *volume)
{
    for(int i = 0; i < DRIVE_COUNT; i++)
        if(mounts[i].volume == volume)
        {
            mounts[i].users++;
            return;
        }
}

void vfs_release(fs_volume *volume)
{
    for(int i = 0; i < DRIVE_COUNT; i++)
        if(mounts[i].volume == volume)
        {
            if(mounts[i].users) mounts[i].users--;

            return;
        }

    for(retired **link = &retired_volumes; *link; link = &(*link)->next)
        if((*link)->volume == volume)
        {
            retired *r = *link;

            if(--r->users) return;

            // Its media is gone: nothing is written back.
            fs_unmount(r->volume);
            *link = r->next;
            kfree(r);
            return;
        }
}

bool vfs_valid(fs_volume *volume)
{
    for(retired *r = retired_volumes; r; r = r->next)
        if(r->volume == volume) return false;

    return true;
}

fs_status vfs_device(const char *path, char device[9])
{
    char         canonical[FS_PATH_MAX];
    int          drive;
    fs_path_kind kind;

    if(fs_path_resolve(path, vfs_assigned(current_drive), directory_of, NULL, canonical, sizeof(canonical), &drive,
                       &kind) != FS_PATH_OK ||
       kind != FS_PATH_DEVICE || !fs_device_name(canonical, device))
        return FS_NOT_FOUND;

    // What precedes the device's name: nothing, "X:", or a directory ending with its separator.
    size_t length = base_strlen(path);

    while(length && path[length - 1] != '\\' && path[length - 1] != '/' && !(length == 2 && path[1] == ':')) length--;

    if(!length) return FS_OK;

    char directory[FS_PATH_MAX];

    if(length >= sizeof(directory)) return FS_NAME_INVALID;

    base_memcpy(directory, path, length);
    directory[length] = '\0';

    // A server's share has its devices on the server.
    if((directory[0] == '\\' || directory[0] == '/') && (directory[1] == '\\' || directory[1] == '/')) return FS_OK;

    // As on DOS, a device is in every directory that exists, and in \DEV, which needs none: "C:\TEMP\NUL" names NUL
    // while C:\TEMP is a directory, which makes IF EXIST C:\TEMP\NUL DOS's test for a directory.
    const char *below = directory[1] == ':' ? directory + 2 : directory;

    if(!base_strcasecmp(below, "\\DEV\\") || !base_strcasecmp(below, "/DEV/"))
    {
        if(below == directory) return FS_OK;

        base_strlcpy(directory + 2, "\\", sizeof(directory) - 2);
    }

    fs_volume *volume;
    fs_entry   entry;
    fs_status  status = vfs_lookup(directory, &volume, &entry);

    return status == FS_OK && (entry.attributes & FS_ATTR_DIRECTORY) ? FS_OK : FS_NOT_DIRECTORY;
}

fs_status vfs_parent(const char *path, int *drive, fs_volume **volume, fs_entry *directory, char *name, size_t size)
{
    char      canonical[FS_PATH_MAX];
    fs_status status = vfs_resolve(path, drive, canonical, sizeof(canonical));

    if(status != FS_OK) return status;

    // "C:" has no last name; otherwise it follows the last backslash.
    char *last = base_strrchr(canonical, '\\');

    if(!last || !last[1]) return FS_NAME_INVALID;

    if(base_strlen(last + 1) >= size) return FS_NAME_INVALID;

    base_strlcpy(name, last + 1, size);
    last[last == canonical + 2 ? 1 : 0] = '\0';

    if((status = vfs_volume(*drive, volume)) != FS_OK) return status;

    status = fs_walk(*volume, canonical + 2, directory);

    if(status == FS_OK && !(directory->attributes & FS_ATTR_DIRECTORY)) status = FS_NOT_DIRECTORY;

    // A missing directory on the way is DOS's "path not found".
    return status == FS_NOT_FOUND ? FS_NOT_DIRECTORY : status;
}

int vfs_current_drive(void) { return current_drive; }

bool vfs_set_current_drive(int drive)
{
    // An assigned letter is current under its own name, its requests going to the drive assigned (D177); a joined
    // drive is no drive (D178).
    if(drive < 0 || drive >= DRIVE_COUNT || !drives_get(vfs_assigned(drive)) || vfs_joined(vfs_assigned(drive)))
        return false;

    current_drive = drive;

    return true;
}

const char *vfs_current_directory(int drive)
{ return drive >= 0 && drive < DRIVE_COUNT ? mounts[drive].directory : "\\"; }

int vfs_assigned(int index)
{ return index >= 0 && index < DRIVE_COUNT && assigned[index] ? assigned[index] - 1 : index; }

bool vfs_joined(int index) { return index >= 0 && index < DRIVE_COUNT && joined[index].host; }

const char *vfs_join_path(int index, int *host)
{
    if(!vfs_joined(index)) return NULL;

    *host = joined[index].host - 1;
    return joined[index].path;
}

/** Whether @p path, on its drive, is @p directory or below it: the rest of it, or NULL. */
static const char *under(const char *path, const char *directory)
{
    size_t n = base_strlen(directory);

    if(base_strncasecmp(path, directory, n) || (path[n] && path[n] != '\\')) return NULL;

    return path + n;
}

/**
 * Turns a canonical path below a drive's join directory into the same path on the joined drive: "C:\\MNT\\SUB"
 * into "D:\\SUB". @p at gets the join directory, empty when the path goes through none.
 */
static fs_status follow_join(int *index, char *canonical, size_t size, char *at, size_t at_size)
{
    at[0] = '\0';

    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        const char *rest;

        if(!joined[i].host || joined[i].host - 1 != *index || !(rest = under(canonical + 2, joined[i].path))) continue;

        char mapped[FS_PATH_MAX];

        mapped[0] = (char)('A' + i);
        mapped[1] = ':';
        base_strlcpy(mapped + 2, *rest ? rest : "\\", sizeof(mapped) - 2);

        if(base_strlen(mapped) >= size) return FS_NAME_INVALID;

        base_strlcpy(at, joined[i].path, at_size);
        base_strlcpy(canonical, mapped, size);
        *index = i;
        return FS_OK;
    }

    return FS_OK;
}

bool vfs_join(int index, int host, const char *path)
{
    if(index < 0 || index >= DRIVE_COUNT || host < 0 || host >= DRIVE_COUNT || index == host) return false;

    if(!path || !base_strcmp(path, "\\") || base_strlen(path) >= FS_PATH_MAX) return false;

    joined[index].host = (int8_t)(host + 1);
    base_strlcpy(joined[index].path, path, sizeof(joined[index].path));
    return true;
}

void vfs_unjoin(int index)
{
    if(index >= 0 && index < DRIVE_COUNT) joined[index].host = 0;
}

bool vfs_assign(int from, int to)
{
    if(from < 0 || from >= DRIVE_COUNT) return false;

    if(to < 0)
    {
        // A current letter that is no drive of its own leaves the drive it was assigned to current.
        if(current_drive == from && assigned[from] && !drives_get(from)) current_drive = assigned[from] - 1;

        assigned[from] = 0;
        return true;
    }

    // To a drive there is, which is not assigned itself; and not to a drive others are assigned to, so that no
    // request goes further than one step.
    if(to >= DRIVE_COUNT || to == from || !drives_get(to) || assigned[to]) return false;

    for(int i = 0; i < DRIVE_COUNT; i++)
        if(assigned[i] == from + 1) return false;

    assigned[from] = (int8_t)(to + 1);
    return true;
}

/**
 * Resolves a path as it is written, without following SUBST drives: "X:\\SUB" stays on X:. ASSIGN's drives are
 * followed: a letter assigned to another drive, written or the current one, is that drive.
 */
static fs_status resolve_written(const char *path, int *drive, char *canonical, size_t size)
{
    fs_path_kind kind;
    char         mapped[FS_PATH_MAX];

    if(path[0] && path[1] == ':')
    {
        int letter = (path[0] | 0x20) - 'a';

        if(letter >= 0 && letter < DRIVE_COUNT && assigned[letter] && base_strlen(path) < sizeof(mapped))
        {
            base_strlcpy(mapped, path, sizeof(mapped));
            mapped[0] = (char)('A' + assigned[letter] - 1);
            path      = mapped;
        }
    }

    switch(fs_path_resolve(path, vfs_assigned(current_drive), directory_of, NULL, canonical, size, drive, &kind))
    {
        case FS_PATH_OK:
            return kind == FS_PATH_FILE ? FS_OK : FS_NOT_FOUND;
        case FS_PATH_BAD_DRIVE:
            return FS_NOT_FOUND;
        default:
            return FS_NAME_INVALID;
    }
}

/** Turns a canonical path on a SUBST drive into the same path on its host: "X:\\SUB" into "C:\\DIR\\SUB". */
static fs_status follow_subst(int *index, char *canonical, size_t size)
{
    const drive *d = drives_get(*index);

    if(!d || d->kind != DRIVE_SUBST) return FS_OK;

    char        mapped[FS_PATH_MAX];
    const char *rest = canonical + 2;
    bool        root = !base_strcmp(d->path, "\\");

    mapped[0] = (char)('A' + d->host);
    mapped[1] = ':';
    mapped[2] = '\0';

    if(!root) base_strlcpy(mapped + 2, d->path, sizeof(mapped) - 2);

    if(root || base_strcmp(rest, "\\")) base_strlcat(mapped, rest, sizeof(mapped));

    if(base_strlen(mapped) >= size) return FS_NAME_INVALID;

    base_strlcpy(canonical, mapped, size);
    *index = d->host;
    return FS_OK;
}

fs_status vfs_resolve(const char *path, int *drive, char *canonical, size_t size)
{
    char      at[FS_PATH_MAX];
    fs_status status = resolve_written(path, drive, canonical, size);

    // A joined drive's letter is no drive while it is joined (D178).
    if(status == FS_OK && vfs_joined(*drive)) return FS_NOT_FOUND;

    if(status == FS_OK) status = follow_subst(drive, canonical, size);

    return status == FS_OK ? follow_join(drive, canonical, size, at, sizeof(at)) : status;
}

bool vfs_subst_in_use(int host, const char *canonical)
{
    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        const drive *d = drives_get(i);

        if(!d || d->kind != DRIVE_SUBST || d->host != host) continue;

        // The drive's directory, or one its current directory goes through.
        if(!base_strcasecmp(d->path, canonical)) return true;

        char current[FS_PATH_MAX];
        int  at = i;

        current[0] = (char)('A' + i);
        current[1] = ':';
        base_strlcpy(current + 2, mounts[i].directory, sizeof(current) - 2);

        if(follow_subst(&at, current, sizeof(current)) == FS_OK && !base_strcasecmp(current + 2, canonical))
            return true;
    }

    return false;
}

fs_status vfs_lookup(const char *path, fs_volume **volume, fs_entry *entry)
{
    char      canonical[FS_PATH_MAX];
    int       drive;
    fs_status status = vfs_resolve(path, &drive, canonical, sizeof(canonical));

    if(status == FS_OK) status = vfs_volume(drive, volume);

    // The canonical path is "C:\...": the part from the backslash names the entry on the volume.
    if(status == FS_OK) status = fs_walk(*volume, canonical + 2, entry);

    return status;
}

/** Number of names in a canonical directory: 0 for "\\", 2 for "\\DIR\\SUB". */
static int depth(const char *directory)
{
    int names = 0;

    for(const char *p = directory; *p; p++)
        if(*p == '\\' && p[1]) names++;

    return names;
}

fs_status vfs_change_directory(const char *path)
{
    char       canonical[FS_PATH_MAX];
    int        written, drive;
    fs_volume *volume;
    fs_entry   entry;
    fs_status  status = resolve_written(path, &written, canonical, sizeof(canonical));
    char       at[FS_PATH_MAX];
    int        host;

    if(status == FS_OK && vfs_joined(written)) status = FS_NOT_FOUND;

    drive = written;

    if(status == FS_OK) status = follow_subst(&drive, canonical, sizeof(canonical));

    host = drive;

    if(status == FS_OK) status = follow_join(&drive, canonical, sizeof(canonical), at, sizeof(at));
    if(status == FS_OK) status = vfs_volume(drive, &volume);
    // The directory is kept with its names as the disk has them, whatever case they were given in.
    char named[FS_PATH_MAX];

    if(status == FS_OK) status = fs_walk_named(volume, canonical + 2, &entry, named, sizeof(named));
    if(status == FS_OK && !(entry.attributes & FS_ATTR_DIRECTORY)) status = FS_NOT_DIRECTORY;

    if(status != FS_OK) return status;

    // Below a join directory, the path on the drive it is on: the join directory, then the joined drive's (D178).
    if(at[0])
    {
        char on_host[FS_PATH_MAX];

        base_strlcpy(on_host, at, sizeof(on_host));

        if(base_strcmp(named, "\\")) base_strlcat(on_host, named, sizeof(on_host));

        base_strlcpy(named, on_host, sizeof(named));
    }

    // A SUBST drive's current directory is below its own root, which is its host's directory.
    const char *kept = named;

    if(written != host)
    {
        for(int skip = depth(drives_get(written)->path); skip > 0 && *kept; skip--)
        {
            kept++;

            while(*kept && *kept != '\\') kept++;
        }

        if(!*kept) kept = "\\";
    }

    base_strlcpy(mounts[written].directory, kept, sizeof(mounts[written].directory));
    return FS_OK;
}

fs_status vfs_add_network(int index, fs_volume *volume)
{
    const drive *d = drives_get(index);

    if(!d || d->kind != DRIVE_NETWORK || mounts[index].volume) return FS_EXISTS;

    mounts[index].volume = volume;
    mounts[index].users  = 0;
    base_strlcpy(mounts[index].directory, "\\", sizeof(mounts[index].directory));
    fs_set_codepage(volume, active_codepage());
    return FS_OK;
}

bool vfs_network_busy(int index) { return index >= 0 && index < DRIVE_COUNT && mounts[index].users; }

fs_status vfs_remove_network(int index, bool force)
{
    const drive *d = drives_get(index);

    if(!d || d->kind != DRIVE_NETWORK) return FS_NOT_FOUND;

    // Files open on the share keep its volume until they are closed, when that is wanted.
    if(mounts[index].users && !force) return FS_LOCKED;

    vfs_drive_gone(index);
    return FS_OK;
}

void vfs_drive_gone(int index)
{
    if(index < 0 || index >= DRIVE_COUNT) return;

    if(mounts[index].volume) retire(&mounts[index]);

    mounts[index].locked_by = 0;
    vfs_drive_ended(index);
}

void vfs_drive_ended(int index)
{
    if(index >= 0 && index < DRIVE_COUNT) base_strlcpy(mounts[index].directory, "\\", sizeof(mounts[index].directory));

    // A drive that goes, or comes, ends the joins to it and of it (D178).
    for(int i = 0; i < DRIVE_COUNT; i++)
        if(i == index || joined[i].host == index + 1) joined[i].host = 0;

    // A drive that goes, or comes, ends the assignments to it and of its letter.
    for(int i = 0; i < DRIVE_COUNT; i++)
        if(i == index || assigned[i] == index + 1)
        {
            if(current_drive == i && !drives_get(i)) current_drive = drives_boot() >= 0 ? drives_boot() : 2;

            assigned[i] = 0;
        }

    if(current_drive == index) current_drive = drives_boot() >= 0 ? drives_boot() : 2;
}

fs_status vfs_list(const char *path, bool (*visit)(void *context, const fs_entry *entry), void *context)
{
    fs_volume *volume;
    fs_entry   directory, entry;
    fs_dir    *dir;
    fs_status  status = vfs_lookup(path, &volume, &directory);

    if(status != FS_OK) return status;

    if(!(directory.attributes & FS_ATTR_DIRECTORY)) return FS_NOT_DIRECTORY;

    status = volume->driver->dir_open(volume, &directory, &dir);

    if(status != FS_OK) return status;

    while((status = volume->driver->dir_read(dir, &entry)) == FS_OK)
        if(!visit(context, &entry)) break;

    volume->driver->dir_close(dir);

    return status == FS_END ? FS_OK : status;
}

fs_status vfs_read_file(const char *path, void *buffer, size_t size, size_t *done)
{
    fs_volume *volume;
    fs_entry   entry;
    fs_file   *file;
    fs_status  status = vfs_lookup(path, &volume, &entry);

    *done = 0;

    if(status != FS_OK) return status;

    if(entry.attributes & FS_ATTR_DIRECTORY) return FS_IS_DIRECTORY;

    status = volume->driver->file_open(volume, &entry, &file);

    if(status != FS_OK) return status;

    status = volume->driver->file_read(file, 0, buffer, size, done);
    volume->driver->file_close(file);

    return status;
}

static bool log_name(void *context, const fs_entry *entry)
{
    char drive = *(const char *)context;

    klog("vfs", "%c:\\%s%s", drive, entry->name, entry->attributes & FS_ATTR_DIRECTORY ? "\\" : "");

    return true;
}

void vfs_show_boot_drive(void)
{
    int            drive = drives_boot();
    fs_volume     *volume;
    fs_volume_info info;

    if(drive < 0) return;

    fs_status status = vfs_volume(drive, &volume);

    if(status == FS_OK) status = volume->driver->info(volume, &info);

    if(status != FS_OK)
    {
        klog("vfs", "%c: cannot be mounted: %s", 'A' + drive, fs_status_text(status));
        return;
    }

    klog("vfs", "%c: %s, label \"%s\"", 'A' + drive, info.type, info.label);

    char letter  = (char)('A' + drive);
    char root[4] = {letter, ':', '\\', '\0'};

    vfs_list(root, log_name, &letter);
}

/** The global password (D239): only its first characters count. */
static char global_password[FS_DRDOS_PASSWORD_LENGTH + 1];

void vfs_set_global_password(const char *password)
{ base_strlcpy(global_password, password ? password : "", sizeof(global_password)); }

static bool path_exists(void *context, const char *path)
{
    (void)context;

    fs_volume *volume;
    fs_entry   entry;

    return vfs_lookup(path, &volume, &entry) == FS_OK;
}

bool vfs_take_passwords(char *path, size_t size, passwords_given *given)
{
    char clean[FS_PATH_MAX];

    if(!passwords_split(path, clean, sizeof(clean), given, path_exists, NULL)) return false;

    base_strlcpy(path, clean, size);
    return true;
}

fs_status vfs_check_passwords(const char *path, uint16_t needs, const passwords_given *given, bool typed_last,
                              bool pattern)
{
    char       canonical[FS_PATH_MAX];
    int        drive;
    fs_volume *volume;

    // What cannot be resolved or mounted fails as it is used.
    if(vfs_resolve(path, &drive, canonical, sizeof(canonical)) != FS_OK || vfs_volume(drive, &volume) != FS_OK)
        return FS_OK;

    // A share's server keeps its own rights.
    if(drives_get(drive) && drives_get(drive)->kind == DRIVE_NETWORK) return FS_OK;

    char *last = base_strrchr(canonical, '\\');

    if(last && last[1] && fs_password_is_file(last + 1) && !fs_password_drdos_volume(volume)) return FS_NOT_FOUND;

    if(pattern)
    {
        if(!last) return FS_OK;

        // The directory of "C:\\*.*" is the root, which has no password.
        last[last == canonical + 2 ? 1 : 0] = '\0';
        needs                               = FS_DRDOS_NEEDS_READ;
        typed_last                          = false;
    }

    return passwords_check(volume, canonical + 2, vfs_current_directory(drive), needs, given,
                           typed_last && given ? given->last : NULL, global_password[0] ? global_password : NULL);
}