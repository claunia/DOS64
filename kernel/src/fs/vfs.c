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
 * @brief The virtual filesystem: drives, their volumes' VPBs and current directories, over the IFS manager (D392).
 *
 * A drive's volume is mounted by polling the file system drivers with FS_MOUNT. When removable media changes, the
 * volume in the drive is mounted afresh; a volume of the same number and label is the one there was, which keeps its
 * VPB and its open files, as a diskette taken out and put back does. One that went with files open on it is told so
 * (MOUNT_VOL_REMOVED) and stays, without reaching a disk, until they are closed. A volume an instance of an FSD took is
 * offered to that FSD's later instances, each IFS= line of it after the one that made that instance, and each that
 * takes it gives it a drive of its own, from the next free letter, which only that instance mounts from then on.
 */

#include <base/format.h>
#include <base/string.h>

#include "block/bcache.h"
#include "console/con.h"
#include "core/clock.h"
#include "core/log.h"
#include "core/redirect.h"
#include "dev/rtc.h"
#include "fs/drives.h"
#include "fs/security.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "proc/critical.h"
#include "proc/handles.h"
#include "proc/hooks.h"
#include "proc/syscalls.h"

typedef struct
{
    unsigned short hvpb;        ///< The volume's VPB, 0 while none is mounted.
    block_device  *device;      ///< What the volume was mounted on.
    uint32_t       generation;  ///< Media generation at mount.
    char           directory[FS_PATH_MAX];
    uint64_t       locked_by;  ///< The process that locked the volume, or 0.

    /** A drive of a further instance of an FSD on another drive's volume: that instance, and only it, mounts it. */
    const ifs_fsd *fsd;
    unsigned short instance;
} mounted_drive;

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
 * call that returns it gives the program the error this says, as DOS's critical errors did, or the FSD's own DOS error
 * that the router kept (ifs_error()), whichever came last.
 */
static block_status io_failure = BLOCK_ERROR;

void vfs_io_failed(block_status status)
{
    if(status == BLOCK_OK) return;

    io_failure = status;
    ifs_error_forget();
}

void vfs_io_forget(void)
{
    io_failure = BLOCK_ERROR;
    ifs_error_forget();
}

uint16_t vfs_io_error(void)
{
    uint16_t error = ifs_error();

    if(!error) error = block_status_error(io_failure);

    io_failure = BLOCK_ERROR;

    return error;
}

const nls_codepage *vfs_codepage(void) { return active_codepage(); }

static void unmount(mounted_drive *m)
{
    if(m->hvpb) ifs_release(m->hvpb);

    m->hvpb = 0;
}

/** Lets a drive's volume go, as its media did: open files keep it, without reaching the disk, until they are closed. */
static void retire(mounted_drive *m)
{
    ifs_vpb *v = ifs_vpb_get(m->hvpb);

    if(v && v->users)
    {
        ifs_volume_removed(m->hvpb);
        m->hvpb = 0;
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

/**
 * Mounts the volume of drive @p d, @p index, on a VPB: the FSDs are polled with its first sector, or only instance
 * @p instance of @p fsd when it is given.
 */
static fs_status mount_with(int index, const drive *d, const ifs_fsd *fsd, unsigned short instance,
                            unsigned short *hvpb)
{
    block_device *device = d->device;
    uint8_t      *boot   = kmalloc(device->sector_size);

    if(!boot) return FS_NO_MEMORY;

    block_status read = bcache_read(device, 0, 1, boot);
    fs_status    status;

    if(read != BLOCK_OK)
    {
        vfs_io_failed(read);
        status = FS_IO_ERROR;
    }
    else
    {
        const block_device *disk  = device;
        uint16_t            flags = device->read_only ? VPI_READONLY : 0;

        while(disk->parent) disk = disk->parent;

        if(disk->removable) flags |= VPI_REMOVABLE;

        status = fsd ? ifs_mount_instance(fsd, instance, device, device->sector_size, device->sectors, flags, index,
                                          boot, hvpb)
                     : ifs_mount(device, device->sector_size, device->sectors, flags, index, boot, hvpb);
    }

    kfree(boot);
    return status;
}

static fs_status mount(int index, const drive *d, unsigned short *hvpb)
{ return mount_with(index, d, mounts[index].fsd, mounts[index].instance, hvpb); }

/** The drive of instance @p instance of @p fsd on @p device, or -1. */
static int instance_drive(const block_device *device, const ifs_fsd *fsd, unsigned short instance)
{
    for(int i = 0; i < DRIVE_COUNT; i++)
        if(mounts[i].fsd == fsd && mounts[i].instance == instance && drives_get(i) && drives_get(i)->device == device)
            return i;

    return -1;
}

/**
 * Offers the volume just mounted on drive @p index to the later instances of the FSD that took it, never to another
 * FSD: each that takes it, and has no drive on that device yet, gets one, from the next free letter.
 */
static void further_instances(int index)
{
    const drive   *d = drives_get(index);
    ifs_vpb       *v = ifs_vpb_get(mounts[index].hvpb);
    const ifs_fsd *f = v ? v->fsd : NULL;

    if(!d || !f) return;

    for(unsigned short i = (unsigned short)(v->fsi.vpi_instance + 1); i < f->instances; i++)
    {
        unsigned short h = 0;

        if(instance_drive(d->device, f, i) >= 0 || mount_with(index, d, f, i, &h) != FS_OK) continue;

        int letter = drives_add_like(index);

        if(letter < 0)
        {
            klog("vfs", "no drive letter is free for instance %u of %s on %c:", i, f->name, 'A' + index);
            ifs_release(h);
            continue;
        }

        ifs_vpb_get(h)->fsi.vpi_drive = (unsigned char)letter;
        mounts[letter].hvpb           = h;
        mounts[letter].device         = d->device;
        mounts[letter].generation     = mounts[index].generation;
        mounts[letter].locked_by      = 0;
        mounts[letter].fsd            = f;
        mounts[letter].instance       = i;
        base_strlcpy(mounts[letter].directory, "\\", sizeof(mounts[letter].directory));
        klog("vfs", "%c: instance %u of %s, on the volume of %c:", 'A' + letter, i, f->name, 'A' + index);
    }
}

void vfs_unmount(int drive)
{
    if(drive < 0 || drive >= DRIVE_COUNT) return;

    unmount(&mounts[drive]);
    mounts[drive].generation = 0;
}

void vfs_mount_instances(void)
{
    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        const drive   *d = drives_get(i);
        unsigned short hvpb;

        if(!d || !d->device || d->kind == DRIVE_SUBST || d->kind == DRIVE_NETWORK || mounts[i].fsd ||
           mounts[i].locked_by)
            continue;

        // A fixed disk's volume is mounted now, which offers it to the further instances; removable media's are, as
        // they are first read.
        if(mounts[i].hvpb)
            further_instances(i);
        else if(d->kind == DRIVE_FIXED)
            vfs_volume(i, &hvpb);
    }
}

/** Mounts the volume of an other system's partition just given drive @p index: whether an FSD took it. */
static bool other_volume_taken(int index)
{
    unsigned short hvpb;

    return vfs_volume(index, &hvpb) == FS_OK;
}

void vfs_mount_other_systems(block_device *disk)
{
    // Only an FSD loaded from a file reads what DOS64 has not built in.
    for(const ifs_fsd *f = ifs_next_fsd(NULL); f; f = ifs_next_fsd(f))
        if(!f->builtin)
        {
            drives_offer_other_systems(disk, other_volume_taken);
            return;
        }
}

fs_status vfs_volume(int index, unsigned short *hvpb)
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
    if(d->kind == DRIVE_SUBST) return vfs_volume(d->host, hvpb);

    // A network drive's volume is attached when the share is connected, and stays until it is disconnected.
    if(d->kind == DRIVE_NETWORK)
    {
        if(!mounts[index].hvpb) return FS_NOT_READY;

        *hvpb = mounts[index].hvpb;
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
    bool changed = false;

    if(disk->removable)
    {
        block_check_media(disk);

        changed = m->hvpb && (m->device != d->device || m->generation != disk->generation || !disk->media_present);

        // Open files keep the old volume, which no longer reaches the disk; it goes when they are closed.
        if(changed && (m->device != d->device || !disk->media_present))
        {
            retire(m);
            changed = false;
        }

        // DOS's "Not ready reading drive A", for the critical-error handler.
        if(!disk->media_present)
        {
            critical_note(index, NULL, false, 0);
            return FS_NOT_READY;
        }
    }

    if(!m->hvpb || changed)
    {
        unsigned short fresh  = 0;
        fs_status      status = mount(index, d, &fresh);

        if(status != FS_OK)
        {
            // A boot sector that cannot be read is DOS's "Not ready reading drive A", or its "General failure".
            if(status == FS_IO_ERROR) critical_note(index, NULL, false, 0);

            if(changed) retire(m);

            return status;
        }

        // The same volume, put back, as a diskette taken out and put in again: the one there was stays, unless its
        // write protection changed, which its FSD only learns when mounting it. Then the fresh one takes its place,
        // with the drive's current directory, still there.
        bool same = changed && ifs_same_volume(fresh, m->hvpb);

        if(same && !((ifs_vpb_get(fresh)->fsi.vpi_flags ^ ifs_vpb_get(m->hvpb)->fsi.vpi_flags) & VPI_READONLY))
        {
            ifs_volume_removed(fresh);
            ifs_release(fresh);
        }
        else
        {
            char directory[FS_PATH_MAX];

            base_strlcpy(directory, m->directory, sizeof(directory));

            if(changed) retire(m);
            if(same) base_strlcpy(m->directory, directory, sizeof(m->directory));

            m->hvpb   = fresh;
            m->device = d->device;
        }

        m->generation = disk->generation;

        if(!m->fsd) further_instances(index);
    }

    *hvpb = m->hvpb;

    return FS_OK;
}

fs_status vfs_volume_info(int drive, fs_volume_info *info)
{
    unsigned short hvpb;
    fs_status      status = vfs_volume(drive, &hvpb);

    return status == FS_OK ? ifs_volume_info(hvpb, info) : status;
}

/** A name for the FSD of drive @p drive's volume @p hvpb, with the drive's current directory. */
static void fill_target(int drive, unsigned short hvpb, const char *canonical, ifs_target *t)
{
    base_memset(&t->cdfsi, 0, sizeof(t->cdfsi));
    base_memset(&t->cdfsd, 0, sizeof(t->cdfsd));
    t->drive = drive;
    t->hvpb  = hvpb;
    base_strlcpy(t->name, canonical, sizeof(t->name));

    t->cdfsi.cdi_hVPB      = hvpb;
    t->cdfsi.cdi_end       = 2;
    t->cdfsi.cdi_curdir[0] = (char)('A' + drive);
    t->cdfsi.cdi_curdir[1] = ':';
    base_strlcpy(t->cdfsi.cdi_curdir + 2, mounts[drive].directory, sizeof(t->cdfsi.cdi_curdir) - 2);
    t->cdfsi.cdi_flags = (char)(CDI_ISCURRENT | (!base_strcmp(mounts[drive].directory, "\\") ? CDI_ISROOT : 0));

    // Where the current directory ends in the name, when the name starts with it.
    size_t length = base_strlen(t->cdfsi.cdi_curdir);

    t->cur_end = 0xFFFF;

    if(!base_strncasecmp(t->name, t->cdfsi.cdi_curdir, length) && (t->name[length] == '\\' || !t->name[length]))
        t->cur_end = (unsigned short)length;
}

/**
 * A name for the FSD of a UNC name's share: its VPB in its cdfsi, the share's root at cdi_end, and no current
 * directory, which the kernel never gives a share without a letter.
 */
static fs_status unc_target(const char *canonical, ifs_target *t)
{
    unsigned short hvpb, root;
    fs_status      status = redirect_unc_share(canonical, &hvpb, &root);

    if(status != FS_OK) return status;

    base_memset(&t->cdfsi, 0, sizeof(t->cdfsi));
    base_memset(&t->cdfsd, 0, sizeof(t->cdfsd));
    t->drive = VFS_UNC;
    t->hvpb  = hvpb;
    base_strlcpy(t->name, canonical, sizeof(t->name));
    t->cdfsi.cdi_hVPB = hvpb;
    t->cdfsi.cdi_end  = root;
    base_memcpy(t->cdfsi.cdi_curdir, canonical, root);
    t->cdfsi.cdi_curdir[root]     = '\\';
    t->cdfsi.cdi_curdir[root + 1] = '\0';
    t->cdfsi.cdi_flags            = CDI_ISROOT;
    t->cur_end                    = 0xFFFF;
    return FS_OK;
}

fs_status vfs_target_canonical(const char *canonical, ifs_target *target)
{
    if(canonical[0] == '\\' && canonical[1] == '\\') return unc_target(canonical, target);

    int drive = (canonical[0] | 0x20) - 'a';

    if(drive < 0 || drive >= DRIVE_COUNT || canonical[1] != ':') return FS_NAME_INVALID;

    unsigned short hvpb;
    fs_status      status = vfs_volume(drive, &hvpb);

    if(status == FS_OK) fill_target(drive, hvpb, canonical, target);

    return status;
}

fs_status vfs_target(const char *path, ifs_target *target)
{
    char      canonical[FS_PATH_MAX];
    int       drive;
    fs_status status = vfs_resolve_unc(path, &drive, canonical, sizeof(canonical));

    if(status != FS_OK) return status;

    if(drive == VFS_UNC) return unc_target(canonical, target);

    unsigned short hvpb;

    if((status = vfs_volume(drive, &hvpb)) != FS_OK) return status;

    fill_target(drive, hvpb, canonical, target);
    return FS_OK;
}

/** Writes @p path ("\\DIR") of drive @p index anew for the new code page; the root when it is no longer there. */
static void recode_directory(int index, const nls_codepage *from, const char *path, char *out, size_t size)
{
    unsigned short hvpb = mounts[index].hvpb;
    char           name[FS_PATH_MAX];
    ifs_target    *t      = hvpb && base_strcmp(path, "\\") ? kmalloc(sizeof(*t)) : NULL;
    fs_status      status = FS_NOT_FOUND;

    if(t)
    {
        name[0] = (char)('A' + index);
        name[1] = ':';
        base_strlcpy(name + 2, path, sizeof(name) - 2);
        fill_target(index, hvpb, name, t);

        uint16_t number = from->number;

        status = ifs_fsctl_path(t, FSCTL_FUNC_RECODE, &number, sizeof(number), name, sizeof(name), NULL);

        // An FSD whose names no code page changes has none to rewrite: the directory stays while it is there.
        if(status == FS_UNSUPPORTED)
        {
            fs_entry *e = kmalloc(sizeof(*e));

            fill_target(index, hvpb, name, t);
            status = !e ? FS_NO_MEMORY : ifs_info(t, e);

            if(status == FS_OK && !(e->attributes & FS_ATTR_DIRECTORY)) status = FS_NOT_FOUND;

            base_strlcpy(name, path, sizeof(name));
            kfree(e);
        }

        kfree(t);
    }

    if(status != FS_OK)
    {
        if(base_strcmp(path, "\\") && hvpb) klog("vfs", "%c:%s is not found in the new code page", 'A' + index, path);

        base_strlcpy(out, hvpb ? "\\" : path, size);
        return;
    }

    base_strlcpy(out, name, size);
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
    uint16_t number = new_codepage->number;

    ifs_fsctl_all(FSCTL_FUNC_CODEPAGE, &number, sizeof(number));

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

    // Another instance's drive on the same volume would reach it too.
    for(int i = 0; i < DRIVE_COUNT; i++)
        if(i != index && (mounts[i].fsd || mounts[index].fsd) && mounts[i].hvpb && drives_get(i) &&
           drives_get(i)->kind != DRIVE_SUBST && drives_get(i)->device == d->device)
            return FS_LOCKED;

    mounted_drive *m = &mounts[index];

    if(m->locked_by) return m->locked_by == owner ? FS_OK : FS_LOCKED;

    // Files open on it would be written to a volume that is changing under them.
    if(ifs_vpb_get(m->hvpb) && ifs_vpb_get(m->hvpb)->users) return FS_LOCKED;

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
        if(on_disk(drives_get(i), disk) &&
           ((ifs_vpb_get(mounts[i].hvpb) && ifs_vpb_get(mounts[i].hvpb)->users) || mounts[i].locked_by))
            return FS_LOCKED;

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

void vfs_flush_all(void) { ifs_shutdown(sft_commit_all); }

void vfs_process_ended(uint64_t owner)
{
    for(int i = 0; i < DRIVE_COUNT; i++)
        if(mounts[i].locked_by == owner) vfs_unlock(i, owner);
}

void vfs_release(unsigned short hvpb)
{
    ifs_vpb *v = ifs_vpb_get(hvpb);

    // Its media is gone, and with its last user so is it: nothing is written back.
    if(v && v->removed && !v->users) ifs_release(hvpb);
}

bool vfs_valid(unsigned short hvpb)
{
    ifs_vpb *v = ifs_vpb_get(hvpb);

    return v && !v->removed;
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

    fs_entry  entry;
    fs_status status = vfs_lookup(directory, &entry);

    return status == FS_OK && (entry.attributes & FS_ATTR_DIRECTORY) ? FS_OK : FS_NOT_DIRECTORY;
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
            if(kind == FS_PATH_NETWORK) *drive = VFS_UNC;

            return kind == FS_PATH_FILE || kind == FS_PATH_NETWORK ? FS_OK : FS_NOT_FOUND;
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
    fs_status status = vfs_resolve_unc(path, drive, canonical, size);

    // UNC names are only for the calls that take them.
    return status == FS_OK && *drive == VFS_UNC ? FS_NOT_FOUND : status;
}

fs_status vfs_resolve_unc(const char *path, int *drive, char *canonical, size_t size)
{
    char      at[FS_PATH_MAX];
    fs_status status = resolve_written(path, drive, canonical, size);

    // A UNC name is its server's: no SUBST, JOIN or ASSIGN applies.
    if(status == FS_OK && *drive == VFS_UNC) return FS_OK;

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

fs_status vfs_lookup(const char *path, fs_entry *entry)
{
    ifs_target *t = kmalloc(sizeof(*t));

    if(!t) return FS_NO_MEMORY;

    fs_status status = vfs_target(path, t);

    if(status == FS_OK) status = ifs_info(t, entry);

    kfree(t);
    return status;
}

bool vfs_current_prefix(const char *canonical)
{
    if(!canonical[0] || canonical[1] != ':') return false;

    int    host   = (canonical[0] | 0x20) - 'a';
    size_t length = base_strlen(canonical);

    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        const drive *d = drives_get(i);
        char         current[FS_PATH_MAX];
        int          at = i;

        if(!d || d->kind == DRIVE_NETWORK) continue;

        current[0] = (char)('A' + i);
        current[1] = ':';
        base_strlcpy(current + 2, mounts[i].directory, sizeof(current) - 2);

        // A SUBST drive's current directory, and its own directory, are its host's.
        if(follow_subst(&at, current, sizeof(current)) != FS_OK || at != host) continue;

        if(!base_strncasecmp(current, canonical, length) && (current[length] == '\\' || !current[length])) return true;
    }

    return false;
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
    char           canonical[FS_PATH_MAX];
    int            written, drive;
    unsigned short hvpb;
    fs_status      status = resolve_written(path, &written, canonical, sizeof(canonical));
    char           at[FS_PATH_MAX];
    int            host;

    if(status == FS_OK && vfs_joined(written)) status = FS_NOT_FOUND;

    drive = written;

    if(status == FS_OK) status = follow_subst(&drive, canonical, sizeof(canonical));

    host = drive;

    if(status == FS_OK) status = follow_join(&drive, canonical, sizeof(canonical), at, sizeof(at));
    if(status == FS_OK) status = vfs_volume(drive, &hvpb);

    // The directory is kept with its names as the disk has them, whatever case they were given in, and by the long
    // names of those given by their aliases, so that a code page or a clash that changes an alias leaves it (D392).
    char        named[FS_PATH_MAX];
    ifs_target *t = status == FS_OK ? kmalloc(sizeof(*t)) : NULL;
    fs_entry   *e = status == FS_OK ? kmalloc(sizeof(*e)) : NULL;

    if(status == FS_OK && (!t || !e)) status = FS_NO_MEMORY;

    if(status == FS_OK)
    {
        fill_target(drive, hvpb, canonical, t);

        // The root is always there; another directory is checked by its FSD.
        if(base_strcmp(canonical + 2, "\\")) status = ifs_chdir(t);

        if(status == FS_OK) status = ifs_named(t, named, sizeof(named));
        if(status == FS_OK)
        {
            status = ifs_long_names(t, e, named, sizeof(named));
            vfs_release(hvpb);
        }

        // The FSD's name has the drive, which the directory kept does not.
        if(status == FS_OK) base_memmove(named, named + 2, base_strlen(named + 2) + 1);

        if(status == FS_OK && !named[0]) base_strlcpy(named, "\\", sizeof(named));

        if(status == FS_NOT_FOUND) status = FS_NOT_DIRECTORY;
    }

    kfree(t);
    kfree(e);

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

int vfs_attach_drive(int index, const ifs_fsd *fsd, const char *shown, void *data, unsigned short length)
{
    char name[3] = {(char)('A' + index), ':', '\0'};

    // A letter DOS has room for (LASTDRIVE), and never A: or B:, which are the floppies' even without a drive.
    if(index < 2 || index >= drive_last()) return DOS64_E_INVALID_DRIVE;

    // A lost drive keeps its letter, for its disk to come back to (D249).
    if(drives_get(index) || drives_lost(index) || mounts[index].hvpb) return DOS64_E_ALREADY_ASSIGNED;

    if(drives_add_network(index, shown && *shown ? shown : fsd->name) < 0) return DOS64_E_ALREADY_ASSIGNED;

    unsigned short hvpb  = 0;
    int            error = ifs_attach(fsd, name, index, data, length, &hvpb);

    if(error)
    {
        drives_remove_network(index);
        return error;
    }

    mounts[index].hvpb = hvpb;
    base_strlcpy(mounts[index].directory, "\\", sizeof(mounts[index].directory));
    return 0;
}

fs_status vfs_detach_drive(int index, bool force)
{
    const drive *d = drives_get(index);
    ifs_vpb     *v = d && d->kind == DRIVE_NETWORK ? ifs_vpb_get(mounts[index].hvpb) : NULL;

    if(!v || !v->attached[0]) return FS_NOT_FOUND;

    if(v->users && !force) return FS_SHARING_VIOLATION;

    // The VPB's release detaches it: now, or as the last file open on it is closed.
    vfs_drive_gone(index);
    drives_remove_network(index);
    return FS_OK;
}

bool vfs_network_busy(int index)
{
    ifs_vpb *v = index >= 0 && index < DRIVE_COUNT ? ifs_vpb_get(mounts[index].hvpb) : NULL;

    return v && v->users;
}

void vfs_drive_gone(int index)
{
    if(index < 0 || index >= DRIVE_COUNT) return;

    if(mounts[index].hvpb) retire(&mounts[index]);

    mounts[index].locked_by = 0;
    mounts[index].fsd       = NULL;
    mounts[index].instance  = 0;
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
    char        pattern[FS_PATH_MAX];
    ifs_target *t      = kmalloc(sizeof(*t));
    fs_entry   *entry  = kmalloc(sizeof(*entry));
    size_t      length = base_strlen(path);
    fs_status   status = t && entry ? FS_OK : FS_NO_MEMORY;

    // Every entry of the directory: "DIR\*".
    if(status == FS_OK && length + 3 > sizeof(pattern)) status = FS_NAME_INVALID;

    if(status == FS_OK)
    {
        base_strlcpy(pattern, path, sizeof(pattern));

        if(length && pattern[length - 1] != '\\' && pattern[length - 1] != '/' && pattern[length - 1] != ':')
            base_strlcat(pattern, "\\", sizeof(pattern));

        base_strlcat(pattern, "*", sizeof(pattern));
        status = vfs_target(pattern, t);
    }

    if(status == FS_OK)
    {
        ifs_search search;
        uint64_t   position;

        status = ifs_find_first(t, FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_DIRECTORY, &search, entry, &position);

        while(status == FS_OK && visit(context, entry)) status = ifs_find_next(&search, entry, &position);

        if(search.hvpb)
        {
            unsigned short hvpb = search.hvpb;

            ifs_find_close(&search);
            vfs_release(hvpb);
        }

        if(status == FS_END) status = FS_OK;
    }

    kfree(entry);
    kfree(t);
    return status;
}

/** Opens a file of a path for the kernel, through its FSD: existing, or made with @p attributes when @p create. */
/**
 * A name of the kernel's own for its FSD: a path, or a canonical name of a joined drive, which the passwords' files of
 * a directory reached through a join directory have.
 */
static fs_status kernel_target(const char *path, ifs_target *t)
{
    fs_status status = vfs_target(path, t);
    int       drive  = (path[0] | 0x20) - 'a';

    if(status == FS_NOT_FOUND && path[0] && path[1] == ':' && path[2] == '\\' && vfs_joined(drive))
        status = vfs_target_canonical(path, t);

    return status;
}

static fs_status open_path(const char *path, uint32_t mode, bool create, uint8_t attributes, ifs_file *file)
{
    ifs_target *t = kmalloc(sizeof(*t));

    if(!t) return FS_NO_MEMORY;

    fs_status status = kernel_target(path, t);

    if(status == FS_OK)
        status = ifs_open(t, mode,
                          create ? OPEN_ACTION_REPLACE_IF_EXISTS | OPEN_ACTION_CREATE_IF_NEW
                                 : OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW,
                          attributes, file, NULL);

    kfree(t);
    return status;
}

static void close_file(ifs_file *file)
{
    unsigned short hvpb = file->hvpb;

    ifs_close(file, FS_CL_FORSYS);
    vfs_release(hvpb);
}

fs_status vfs_read_file(const char *path, void *buffer, size_t size, size_t *done)
{
    ifs_file  file;
    fs_status status = open_path(path, DOS64_OPEN_READ, false, 0, &file);

    *done = 0;

    if(status != FS_OK) return status == FS_LOCKED ? FS_IS_DIRECTORY : status;

    status = ifs_read(&file, buffer, size, done);
    close_file(&file);

    return status;
}

fs_status vfs_write_file(const char *path, const void *data, size_t size, uint8_t attributes)
{
    ifs_file  file;
    size_t    done   = 0;
    fs_status status = open_path(path, DOS64_OPEN_READ_WRITE, true, attributes, &file);

    if(status != FS_OK) return status;

    status = ifs_write(&file, data, size, &done);

    if(status == FS_OK && done != size) status = FS_NO_SPACE;

    close_file(&file);
    return status;
}

fs_status vfs_delete_file(const char *path)
{
    ifs_target *t = kmalloc(sizeof(*t));

    if(!t) return FS_NO_MEMORY;

    fs_status status = kernel_target(path, t);

    if(status == FS_OK) status = ifs_delete(t);

    kfree(t);
    return status == FS_NOT_FOUND ? FS_OK : status;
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
    fs_volume_info info;

    if(drive < 0) return;

    fs_status status = vfs_volume_info(drive, &info);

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

    fs_entry entry;

    return vfs_lookup(path, &entry) == FS_OK;
}

bool vfs_take_passwords(char *path, size_t size, passwords_given *given)
{
    char clean[FS_PATH_MAX];

    if(!passwords_split(path, clean, sizeof(clean), given, path_exists, NULL)) return false;

    base_strlcpy(path, clean, size);
    return true;
}

/** A name of a drive's volume, "X:" and @p path from its root. */
static void drive_name(const vfs_passwords *v, const char *path, char *name, size_t size)
{
    name[0] = (char)('A' + v->drive);
    name[1] = ':';
    base_strlcpy(name + 2, path, size - 2);
}

static fs_status pw_lookup(void *context, const char *path, fs_entry *entry)
{
    vfs_passwords *v = context;

    if(!base_strcmp(path, "\\"))
    {
        base_memset(entry, 0, sizeof(*entry));
        entry->attributes = FS_ATTR_DIRECTORY;
        return FS_OK;
    }

    ifs_target *t = kmalloc(sizeof(*t));

    if(!t) return FS_NO_MEMORY;

    // A search for the name gives it with both its names, as the disk has them.
    drive_name(v, path, t->name, sizeof(t->name));
    fill_target(v->drive, v->hvpb, t->name, t);

    const char *name = base_strrchr(path, '\\') + 1;
    ifs_search  search;
    uint64_t    position;
    fs_status   status =
        ifs_find_first(t, FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_DIRECTORY, &search, entry, &position);

    while(status == FS_OK && nls_utf8_casecmp(entry->name, name) &&
          !(entry->short_name[0] && !nls_utf8_casecmp(entry->short_name, name)))
        status = ifs_find_next(&search, entry, &position);

    if(search.hvpb)
    {
        ifs_find_close(&search);
        vfs_release(v->hvpb);
    }

    kfree(t);
    return status == FS_END ? FS_NOT_FOUND : status;
}

static fs_status pw_read(void *context, const char *path, uint8_t **data, size_t *size)
{
    vfs_passwords *v = context;
    char           name[FS_PATH_MAX];
    ifs_file       file;
    ifs_target    *t = kmalloc(sizeof(*t));

    *data = NULL;
    *size = 0;

    if(!t) return FS_NO_MEMORY;

    drive_name(v, path, name, sizeof(name));
    fill_target(v->drive, v->hvpb, name, t);

    fs_status status =
        ifs_open(t, DOS64_OPEN_READ, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, NULL);

    kfree(t);

    if(status != FS_OK) return status;

    size_t length = file.fsi.sfi_sizel > 0x100000 ? 0 : (size_t)file.fsi.sfi_sizel, done = 0;

    if(!length || !(*data = kmalloc(length)))
        status = length ? FS_NO_MEMORY : FS_CORRUPT;
    else if((status = ifs_read(&file, *data, length, &done)) == FS_OK && done != length)
        status = FS_CORRUPT;

    if(status != FS_OK)
    {
        kfree(*data);
        *data = NULL;
    }
    else
        *size = length;

    close_file(&file);
    return status;
}

static fs_status pw_write(void *context, const char *path, const uint8_t *data, size_t size)
{
    vfs_passwords *v = context;
    char           name[FS_PATH_MAX];

    drive_name(v, path, name, sizeof(name));

    return size ? vfs_write_file(name, data, size, FS_ATTR_HIDDEN | FS_ATTR_SYSTEM) : vfs_delete_file(name);
}

/** FSCTL_FUNC_DRDOS_PASSWORD on @p path: rights and hash, or with the root whether the volume keeps them. */
static fs_status drdos_password(const vfs_passwords *v, const char *path, uint16_t hash, uint16_t rights)
{
    ifs_target          *t        = kmalloc(sizeof(*t));
    FSCTL_DRDOS_PASSWORD password = {rights, hash};

    if(!t) return FS_NO_MEMORY;

    drive_name(v, path, t->name, sizeof(t->name));
    fill_target(v->drive, v->hvpb, t->name, t);

    fs_status status = ifs_fsctl_path(t, FSCTL_FUNC_DRDOS_PASSWORD, &password, sizeof(password), NULL, 0, NULL);

    kfree(t);
    return status;
}

static fs_status pw_set_drdos(void *context, const char *path, uint16_t hash, uint16_t rights)
{ return drdos_password(context, path, hash, rights); }

void vfs_passwords_of(int drive, unsigned short hvpb, vfs_passwords *out)
{
    out->drive         = drive;
    out->hvpb          = hvpb;
    out->ops.context   = out;
    out->ops.lookup    = pw_lookup;
    out->ops.read      = pw_read;
    out->ops.write     = pw_write;
    out->ops.set_drdos = pw_set_drdos;
    out->ops.allocate  = kmalloc;
    out->ops.release   = kfree;

    // A share's server keeps its own rights: no DR-DOS passwords there, nor a drive to ask by for a UNC name's.
    const ifs_fsd *fsd = ifs_fsd_of(hvpb);

    out->ops.drdos = (!fsd || !(fsd->attribute & FSA_REMOTE)) && drdos_password(out, "\\", 0, 0) == FS_OK;
}

fs_status vfs_check_passwords(const char *path, uint16_t needs, const passwords_given *given, bool typed_last,
                              bool pattern)
{
    char           canonical[FS_PATH_MAX];
    int            drive;
    unsigned short hvpb;

    // What cannot be resolved or mounted fails as it is used.
    if(vfs_resolve(path, &drive, canonical, sizeof(canonical)) != FS_OK || vfs_volume(drive, &hvpb) != FS_OK)
        return FS_OK;

    // A share's server keeps its own rights, and a UNC name never gets here, as vfs_resolve() refuses it.
    if(drives_get(drive) && drives_get(drive)->kind == DRIVE_NETWORK) return FS_OK;

    vfs_passwords volume;

    vfs_passwords_of(drive, hvpb, &volume);

    char *last = base_strrchr(canonical, '\\');

    if(last && last[1] && fs_password_is_file(last + 1) && !volume.ops.drdos) return FS_NOT_FOUND;

    if(pattern)
    {
        if(!last) return FS_OK;

        // The directory of "C:\\*.*" is the root, which has no password.
        last[last == canonical + 2 ? 1 : 0] = '\0';
        needs                               = FS_DRDOS_NEEDS_READ;
        typed_last                          = false;
    }

    return passwords_check(&volume.ops, canonical + 2, vfs_current_directory(drive), needs, given,
                           typed_last && given ? given->last : NULL, global_password[0] ? global_password : NULL);
}