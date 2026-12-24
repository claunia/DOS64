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
 * @file handles.h
 * @brief The system file table and the handle tables of processes.
 *
 * Every open file or device has one entry in the system file table, shared by every handle that refers to it: those
 * DUPLICATE and REDIRECT make, and those a child inherits. An entry closes when its last handle does. Handles 0 to 4
 * are standard input, output and error, AUX and PRN.
 */

#ifndef DOS64_KERNEL_PROC_HANDLES_H
#define DOS64_KERNEL_PROC_HANDLES_H

#include <stdbool.h>
#include <stdint.h>

#include <fs/fs.h>

#include "dev/chardev.h"
#include "fs/ifs.h"
#include "proc/sharing.h"

#define PROCESS_HANDLES 256
#define FILES_DEFAULT   128  ///< System file table entries until FILES= says otherwise.

typedef struct open_file
{
    uint32_t           references;  ///< Handles referring to it; 0 when the entry is free.
    uint32_t           mode;        ///< DOS64_OPEN_* flags.
    const char_device *device;      ///< For a device; NULL for a file.

    // A file: its entry's kernel's part and FSD's part, with its position, size and times (D392).
    bool     is_file;
    int      drive;
    ifs_file ifs;
    char     name[FS_PATH_MAX];  ///< Canonical, as it was opened, for FSH_NAMEFROMSFN.
} open_file;

struct process;

/** FILES=: makes the system file table @p count entries long. It only grows, and only while no file is open. */
bool     sft_set_size(unsigned count);
unsigned sft_size(void);

/** Takes a free entry of the system file table, with one reference. NULL when the table is full. */
open_file *sft_alloc(void);

/** Drops a reference; the last one closes the file or device, and tells what its FSD could not do as it closed. */
fs_status sft_release(open_file *f);

/** The entry of system file number @p sfn, or NULL when it is free. */
open_file *sft_entry(unsigned long sfn);

/**
 * True when a file open in the system file table is the file @p file_id of the volume @p hvpb: deleting or renaming it
 * is refused (D261).
 */
bool sft_entry_open(unsigned short hvpb, uint64_t file_id);

/**
 * Whether the file @p file_id of the volume @p hvpb may be opened with the DOS64_OPEN_* @p mode, as the sharing modes
 * of the entries of the system file table that have it open allow (D264).
 */
share_answer sft_share_check(unsigned short hvpb, uint64_t file_id, uint32_t mode, bool read_only);

/** FS_COMMIT_ALL for every open file, as buffers are committed and at shutdown. */
void sft_commit_all(void);

/** Gives @p f the lowest free handle of @p p. Returns it, or a negated DOS64_E_TOO_MANY_OPEN. */
int64_t handle_install(struct process *p, open_file *f, bool inherit);

/** The entry a handle refers to, or NULL for a handle that is not open. */
open_file *handle_get(struct process *p, int64_t handle);

/**
 * Closes a handle. Returns 0, a negated DOS64_E_INVALID_HANDLE, or the negated error of the file's FSD as it closed, as
 * a write fault of what it had kept to write: the handle is closed all the same.
 */
int64_t handle_close(struct process *p, int64_t handle);

/**
 * Gives a new process its handles: those of its parent that are inherited, or, for the first program, the standard
 * devices: CON as handles 0 to 2, AUX as 3 and PRN as 4.
 */
bool handles_inherit(struct process *parent, struct process *child);

/** Closes every handle of a process. */
void handles_close_all(struct process *p);

/** Registers the handle syscalls. */
void handles_init(void);

#endif  // DOS64_KERNEL_PROC_HANDLES_H