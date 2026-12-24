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
 * @file drives.h
 * @brief Drive letters.
 *
 * Letters are given in the order MS-DOS used: floppies take A: and B:; then the first DOS partition of each hard disk,
 * the logical partitions of each disk, the remaining primary and GPT partitions, CD-ROM drives, and RAM disks.
 */

#ifndef DOS64_KERNEL_FS_DRIVES_H
#define DOS64_KERNEL_FS_DRIVES_H

#include <stdbool.h>

#include <fs/path.h>

#include "block/block.h"

#define DRIVE_COUNT 26

typedef enum
{
    DRIVE_NONE = 0,
    DRIVE_FLOPPY,
    DRIVE_FIXED,
    DRIVE_CDROM,
    DRIVE_RAM,
    DRIVE_SUBST,   ///< A directory of another drive, made a drive by SUBST (D044).
    DRIVE_NETWORK  ///< A share of a server, which NET USE gave a letter (D131): no block device.
} drive_kind;

typedef struct
{
    drive_kind    kind;
    block_device *device;    ///< A partition, or a whole disk without a partition table; a SUBST drive's host's.
    int           host;      ///< A SUBST drive's host drive, 0 for A:; for B: on the A: drive, A:.
    char path[FS_PATH_MAX];  ///< A SUBST drive's directory on its host, "\" or "\DIR\SUB"; a network drive's UNC.
} drive;

/** Gives letters to every volume on the block devices registered so far, and finds the boot drive. */
void drives_init(void);

/** The drive of @p index, 0 for A: to 25 for Z:, or NULL when the letter is not in use. */
const drive *drives_get(int index);

/** Index of the drive DOS64 was started from, or -1 when it is not known. */
int drives_boot(void);

/** The volume the firmware started the loader from, where LOADER.INI is (D262); NULL when it is not known. */
block_device *drives_loader_volume(void);

/**
 * Gives letters to the volumes of a disk, CD or floppy registered after drives_init(), such as a USB drive plugged in
 * later, from the first free one. Nothing before drives_init(), which gives them theirs. Called at a safe point
 * (work_defer_safe()).
 */
void drives_attach(block_device *disk);

/**
 * Gives the partitions of other systems without a letter, Linux's and those holding NTFS or ext4 in a type shared with
 * FAT, of @p disk or of every disk for NULL, each the next free letter while @p takes says that its volume, mounted on
 * that letter, was taken by a file system (D392); a partition not taken gets none.
 */
void drives_offer_other_systems(block_device *disk, bool (*takes)(int index));

/** Takes the letters of a device that went away, and of its partitions and SUBST drives. Called at a safe point. */
void drives_detach(block_device *disk);

/**
 * True for a letter whose disk went away without being removed safely, as a USB disk pulled out, and that no drive
 * has taken since: its files are not gone for good, so it answers "Not ready" and not "no such drive" (D249).
 */
bool drives_lost(int index);

/** Gives up a lost letter, as EJECT does for a disk that is already unplugged: false when it is not one. */
bool drives_forget(int index);

/**
 * Gives a device registered later, as a RAM disk RAMDRIVE.SYS creates, the next free letter from C: below @p limit
 * (DRIVE_COUNT for any, LASTDRIVE's for a driver's disk); a floppy takes A: or B: first, when one is free. Returns the
 * index, or -1 when none is free.
 */
int drives_add(drive_kind kind, block_device *device, int limit);

/**
 * Gives the device of drive @p index a further letter, of the same kind, the next free one from C:, for a further
 * instance of the FSD of its volume (D392). Returns the index, or -1 when none is free.
 */
int drives_add_like(int index);

/**
 * Makes drive @p index a SUBST drive for directory @p path ("\\DIR") of drive @p host. False when the letter is in
 * use or the host is not a drive of its own.
 */
bool drives_subst(int index, int host, const char *path);

/** Gives SUBST drive @p index its directory written anew, as when the code page changes its names' characters. */
bool drives_subst_move(int index, const char *path);

/**
 * Gives letter @p index to a network share named @p unc, or with -1 the highest free letter, as NET USE * does.
 * Returns the index, or -1 when the letter is taken or none is free.
 */
int drives_add_network(int index, const char *unc);

/** Takes a network drive's letter away. False when it is not one. */
bool drives_remove_network(int index);

/** Ends SUBST drive @p index. False when it is not one. */
bool drives_unsubst(int index);

/** Parses a drive given as a letter ("C" or "C:") or a block device name. Returns NULL when there is none. */
block_device *drives_parse(const char *text);

#endif  // DOS64_KERNEL_FS_DRIVES_H