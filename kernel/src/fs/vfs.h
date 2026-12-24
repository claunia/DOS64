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
 * @file vfs.h
 * @brief The virtual filesystem: drives, their volumes' VPBs and current directories, over the IFS manager (D392).
 *
 * Each drive's volume is mounted the first time it is used, by polling the file system drivers with FS_MOUNT, and
 * mounted again when removable media changes; a volume found again, the same number and label, keeps its VPB and its
 * open files. Paths are UTF-8 and resolved like DOS does, against the current drive and each drive's current
 * directory, and reach the FSDs canonical, through the router (fs/ifs.h).
 */

#ifndef DOS64_KERNEL_FS_VFS_H
#define DOS64_KERNEL_FS_VFS_H

#include <fs/fs.h>
#include <fs/path.h>

#include "block/block.h"
#include "fs/ifs.h"
#include "fs/passwords.h"

/**
 * Registers the built-in file system drivers, FAT's, exFAT's and CDs', on lib/fs, and sets the current drive to the
 * boot drive and every current directory to the root.
 */
void vfs_init(void);

/**
 * Sets the code page short names are read and written in on every volume, mounted or not, when the active code page
 * changes (D052). Short names stay bytes; the current directories and SUBST drives' directories are written anew so
 * that they still name the same directories.
 */
void vfs_set_codepage(const nls_codepage *codepage);

/** The active code page, 437 until CHCP or COUNTRY sets another. */
const nls_codepage *vfs_codepage(void);

/** The VPB of a drive's volume, mounting it if needed. */
fs_status vfs_volume(int drive, unsigned short *hvpb);

/** What a drive's volume is: its file system, label, serial number and clusters. */
fs_status vfs_volume_info(int drive, fs_volume_info *info);

/**
 * The DOS error for the FS_IO_ERROR a filesystem returned: why the last sector read or write it asked for failed, as
 * block_status_error() gives it, or the FSD's own DOS error the router kept when that came last (ifs_error()). It is
 * forgotten once told, and is DOS64_E_GENERAL_FAILURE when nothing failed since.
 */
uint16_t vfs_io_error(void);

/** Forgets why a sector or an FSD failed before: each system call starts without a reason recorded. */
void vfs_io_forget(void);

/** Records why a sector an FSD asked for failed, for vfs_io_error(). */
void vfs_io_failed(block_status status);

/** Whether A: and B: are one floppy drive. */
bool vfs_single_floppy(void);

/** Which letter a single floppy drive is now, 0 for A: and 1 for B:; -1 before either is used, or without one. */
int vfs_floppy_letter(void);

/** Makes a single floppy drive letter @p index, 0 or 1, without asking for its diskette: false when it is not one. */
bool vfs_set_floppy_letter(int index);

/** The current drive, 0 for A:. */
int  vfs_current_drive(void);
bool vfs_set_current_drive(int drive);

/** The current directory of a drive: "\" or "\DOS". */
const char *vfs_current_directory(int drive);

/** Changes the current directory of the drive @p path names, like CHDIR. */
fs_status vfs_change_directory(const char *path);

/**
 * Resolves a path to its drive and canonical form, such as "C:\DOS\EDIT.COM". Devices are FS_NOT_FOUND here. A path
 * on a SUBST drive is given on its host drive, as TRUENAME shows it.
 */
fs_status vfs_resolve(const char *path, int *drive, char *canonical, size_t size);

#define VFS_UNC (-2)  ///< The drive of a UNC name, "\\server\share\...", which has none.

/** As vfs_resolve(), but a UNC name, "\\server\share\DIR", is resolved too, its drive VFS_UNC. */
fs_status vfs_resolve_unc(const char *path, int *drive, char *canonical, size_t size);

/** Whether drive @p index is joined to a directory of another drive (D178): its letter is then no drive. */
bool vfs_joined(int index);

/** The directory, on drive @p *host, that joined drive @p index is, or NULL when it is not joined. */
const char *vfs_join_path(int index, int *host);

/**
 * Joins drive @p index to directory @p path ("\\MNT", as the disk names it) of drive @p host: its root is that
 * directory, and its letter no drive. The caller checks the drives and the directory. False for a root or bad numbers.
 */
bool vfs_join(int index, int host, const char *path);

/** Ends drive @p index's join. */
void vfs_unjoin(int index);

/** The drive ASSIGN sends drive @p index's requests to, or @p index itself (D177). */
int vfs_assigned(int index);

/**
 * Sends drive @p from's requests to drive @p to, or with -1 ends that; false when @p to is not a drive, is @p from or
 * is assigned itself, or when another drive is assigned to @p from.
 */
bool vfs_assign(int from, int to);

/** True when @p canonical ("\\DIR") on drive @p host is a SUBST drive's directory or its current directory. */
bool vfs_subst_in_use(int host, const char *canonical);

/**
 * Offers every volume mounted, and every fixed disk's volume, which it mounts, to the later instances of the FSD that
 * took it, giving a drive to each that takes it: after CONFIG.SYS's IFS= lines, and after DEVLOAD makes a further
 * instance (D392).
 */
void vfs_mount_instances(void);

/**
 * Offers the partitions of other systems, of @p disk or of every disk for NULL, which have no letter, to the FSDs
 * loaded from files, giving a letter to each whose volume one takes: after CONFIG.SYS's IFS= lines, after DEVLOAD loads
 * an FSD or makes an instance, and when a disk comes later (D392).
 */
void vfs_mount_other_systems(block_device *disk);

/**
 * Lets drive @p drive's volume go, MOUNT_RELEASE: the next use mounts it again, polling the FSDs as they are then. The
 * hand-over from the boot volume's mini driver to its full one (D392), when no file is open on it.
 */
void vfs_unmount(int drive);

/**
 * Lets go of the volume of a drive whose device went away, as when its media is removed (files open on it fail until
 * they are closed), and forgets its current directory. Called at a safe point (work_defer_safe()).
 */
void vfs_drive_gone(int index);

/** Forgets the current directory of a drive that went away, such as a SUBST drive. */
void vfs_drive_ended(int index);

/**
 * Locks drive @p index for process @p owner: the volume is dismounted, and until it is unlocked no program can use
 * its files. FS_LOCKED when another process holds it or files are open on it.
 */
fs_status vfs_lock(int index, uint64_t owner);

/** Unlocks a volume @p owner locked; it is mounted again when next used. */
fs_status vfs_unlock(int index, uint64_t owner);

/**
 * Prepares @p disk to be removed: every volume on it is written out and dismounted. FS_LOCKED, with nothing done,
 * when files are open on one of them or a program has one locked. The caller then takes its drive letters away.
 */
fs_status vfs_remove_disk(block_device *disk);

/** True when @p owner holds the lock of drive @p index. */
bool vfs_locked_by(int index, uint64_t owner);

/** Unlocks every volume a process locked, when it ends. */
void vfs_process_ended(uint64_t owner);

/**
 * Has every mounted volume write what it keeps of its own, before the power goes: exFAT clears VolumeDirty there, so
 * that a volume switched off cleanly is clean. The disk buffers are written after it, by the caller.
 */
void vfs_flush_all(void);

/** After an open file or a search of a VPB closed: a volume whose media went away is let go with its last. */
void vfs_release(unsigned short hvpb);

/** False for a volume whose media went away: its files must not be used. */
bool vfs_valid(unsigned short hvpb);

/** Whether @p canonical ("C:\DIR") is a drive's current directory or a SUBST drive's directory, or above one. */
bool vfs_current_prefix(const char *canonical);

/**
 * Whether a path names a character device, as DOS did: in any directory that exists, and in \\DEV, "NUL",
 * "C:\\TEMP\\NUL.TXT", "C:\\DEV\\COM1". FS_OK when it does, with its name in @p device; FS_NOT_DIRECTORY when it
 * names one in a directory or on a drive that is not there ("path not found"); FS_NOT_FOUND when it names no device.
 */
fs_status vfs_device(const char *path, char device[9]);

/**
 * Makes a path a name for its FSD: resolved to its drive and canonical form, its drive's volume mounted, and the
 * drive's current directory with it. A UNC name's target has the drive VFS_UNC and the VPB of its share, attached
 * without a letter as it is first named (D392).
 */
fs_status vfs_target(const char *path, ifs_target *target);

/**
 * Makes a canonical name, as vfs_resolve() gave it, a name for its FSD, without resolving it again: a joined drive's
 * names, as "D:\\SUB" for "C:\\MNT\\SUB", are on a letter that is no drive of its own while it is joined (D178).
 */
fs_status vfs_target_canonical(const char *canonical, ifs_target *target);

/** Finds what a path names. */
fs_status vfs_lookup(const char *path, fs_entry *entry);

/**
 * Takes the passwords a program gave after names out of @p path (D239), in place: what is left is the path vfs's other
 * functions take. A name with a ';' of its own keeps it. False when the path is too long.
 */
bool vfs_take_passwords(char *path, size_t size, passwords_given *given);

/**
 * Whether a program may use @p path, without its passwords: its directories, and its last name for @p needs
 * (FS_DRDOS_NEEDS_*) with the password given after it when @p typed_last, as passwords_check says, against the
 * current directory of the path's drive and the global password. With @p pattern, the last name is a pattern, and
 * only the directory it is in is checked, to be read. FS_NOT_FOUND for the file the passwords are kept in, which no
 * program reaches; FS_OK for what is not there, and on drives without passwords.
 */
fs_status vfs_check_passwords(const char *path, uint16_t needs, const passwords_given *given, bool typed_last,
                              bool pattern);

/** A drive's volume as the passwords reach it, through its FSD. */
typedef struct
{
    passwords_volume ops;
    int              drive;
    unsigned short   hvpb;
} vfs_passwords;

/** Makes @p out the passwords' view of drive @p drive's volume @p hvpb. */
void vfs_passwords_of(int drive, unsigned short hvpb, vfs_passwords *out);

/** Sets the global password (D239), tried for every file and directory; NULL or "" removes it. */
void vfs_set_global_password(const char *password);

/**
 * Attaches drive @p index to the remote FSD @p fsd with FS_ATTACH, giving it @p length bytes of @p data, as OS/2's
 * DosFSAttach; @p shown is what the drive is said to be, a share's name. 0, DOS64_E_INVALID_DRIVE for A:, B: and the
 * letters past LASTDRIVE, DOS64_E_ALREADY_ASSIGNED when the letter is in use, or the FSD's error code.
 */
int vfs_attach_drive(int index, const ifs_fsd *fsd, const char *shown, void *data, unsigned short length);

/**
 * Detaches a drive vfs_attach_drive() attached: FS_NOT_FOUND when it is not one, FS_SHARING_VIOLATION while files or
 * searches are open on it, unless @p force, when the FSD lets it go as the last of them is closed.
 */
fs_status vfs_detach_drive(int index, bool force);

/** Whether files or searches are open on network drive @p index. */
bool vfs_network_busy(int index);

/** Calls @p visit for every entry of a directory, until it returns false. */
fs_status vfs_list(const char *path, bool (*visit)(void *context, const fs_entry *entry), void *context);

/** Reads a whole file, up to @p size bytes, into @p buffer. */
fs_status vfs_read_file(const char *path, void *buffer, size_t size, size_t *done);

/** Writes a whole file, made when it is not there, with @p attributes, and emptied first when it is. */
fs_status vfs_write_file(const char *path, const void *data, size_t size, uint8_t attributes);

/** Deletes a file; FS_OK when it is not there. */
fs_status vfs_delete_file(const char *path);

/** Logs the boot drive's volume and the names in its root directory. */
void vfs_show_boot_drive(void);

#endif  // DOS64_KERNEL_FS_VFS_H