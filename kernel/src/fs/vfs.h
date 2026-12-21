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
 * @brief The virtual filesystem: drives, their mounted volumes and current directories.
 *
 * Each drive's volume is mounted the first time it is used, with whichever filesystem driver recognises it, and
 * mounted again when removable media changes. Paths are UTF-8 and resolved like DOS does, against the current drive
 * and each drive's current directory.
 */

#ifndef DOS64_KERNEL_FS_VFS_H
#define DOS64_KERNEL_FS_VFS_H

#include <fs/fs.h>
#include <fs/path.h>

#include "block/block.h"
#include "fs/passwords.h"

/** Sets the current drive to the boot drive and every current directory to the root. */
void vfs_init(void);

/**
 * Sets the code page short names are read and written in on every volume, mounted or not, when the active code page
 * changes (D052). Short names stay bytes; the current directories and SUBST drives' directories are written anew so
 * that they still name the same directories.
 */
void vfs_set_codepage(const nls_codepage *codepage);

/** The volume of a drive, mounting it if needed. */
fs_status vfs_volume(int drive, fs_volume **volume);

/**
 * The DOS error for the FS_IO_ERROR a filesystem returned: why the last sector read or write it asked for failed, as
 * block_status_error() gives it. It is forgotten once told, and is DOS64_E_GENERAL_FAILURE when nothing failed since.
 */
uint16_t vfs_io_error(void);

/** Forgets why a sector failed before: each system call starts without a reason recorded. */
void vfs_io_forget(void);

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
 * Lets go of the volume of a drive whose device went away, as when its media is removed (files open on it fail until
 * they are closed), and forgets its current directory. Called at a safe point (work_defer_safe()).
 */
void vfs_drive_gone(int index);

/** Forgets the current directory of a drive that went away, such as a SUBST drive. */
void vfs_drive_ended(int index);

/** Counts an open file on a volume, so that a media change keeps the volume for it. */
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

void vfs_hold(fs_volume *volume);

/** Undoes vfs_hold(); a volume whose media went away is freed with its last open file. */
void vfs_release(fs_volume *volume);

/** False for a volume whose media went away: its files must not be used. */
bool vfs_valid(fs_volume *volume);

/**
 * Whether a path names a character device, as DOS did: in any directory that exists, and in \\DEV, "NUL",
 * "C:\\TEMP\\NUL.TXT", "C:\\DEV\\COM1". FS_OK when it does, with its name in @p device; FS_NOT_DIRECTORY when it
 * names one in a directory or on a drive that is not there ("path not found"); FS_NOT_FOUND when it names no device.
 */
fs_status vfs_device(const char *path, char device[9]);

/**
 * Finds the directory a path's last name would go in, for creating it: the drive, the volume, the directory entry and
 * the name. FS_NOT_DIRECTORY when the directory does not exist.
 */
fs_status vfs_parent(const char *path, int *drive, fs_volume **volume, fs_entry *directory, char *name, size_t size);

/** Finds what a path names. */
fs_status vfs_lookup(const char *path, fs_volume **volume, fs_entry *entry);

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

/** Sets the global password (D239), tried for every file and directory; NULL or "" removes it. */
void vfs_set_global_password(const char *password);

/** Gives network drive @p index the volume of its share, which is unmounted when the drive goes (D131). */
fs_status vfs_add_network(int index, fs_volume *volume);

/** Whether files are open on network drive @p index. */
bool vfs_network_busy(int index);

/** Lets network drive @p index's volume go: FS_LOCKED while files are open on it, unless @p force. */
fs_status vfs_remove_network(int index, bool force);

/** Calls @p visit for every entry of a directory, until it returns false. */
fs_status vfs_list(const char *path, bool (*visit)(void *context, const fs_entry *entry), void *context);

/** Reads a whole file, up to @p size bytes, into @p buffer. */
fs_status vfs_read_file(const char *path, void *buffer, size_t size, size_t *done);

/** Logs the boot drive's volume and the names in its root directory. */
void vfs_show_boot_drive(void);

#endif  // DOS64_KERNEL_FS_VFS_H