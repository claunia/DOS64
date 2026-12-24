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
 * @file kcompat_host.h
 * @brief What the compatibility layer needs from its host, and what it gives the reader beyond Linux's interfaces.
 */

#ifndef DOS64_NTFS_KCOMPAT_HOST_H
#define DOS64_NTFS_KCOMPAT_HOST_H

#include <stddef.h>
#include <stdint.h>

struct block_device;
struct file_system_type;

/** The services of the environment the reader runs in: the kernel's for NTFS.IFS, the C library's in the tests. */
struct dos64_ntfs_host
{
    /** Allocates @p size bytes, or returns NULL. */
    void *(*alloc)(size_t size);
    /** Frees what alloc() gave. */
    void (*free)(void *p);
    /** Receives one message of the driver, or is NULL to discard them. */
    void (*log)(const char *message);
};

/** Sets the host; called before anything else. */
void dos64_ntfs_set_host(const struct dos64_ntfs_host *host);

/** Reads @p length bytes from @p offset of the device, whatever their alignment; zeros past its end. */
int dos64_ntfs_bdev_read(struct block_device *bdev, unsigned long long offset, void *buffer, size_t length);

/** Runs the work the driver deferred, such as counting the free clusters. */
void dos64_ntfs_run_pending_work(void);

/** The driver's initialisation and exit (its module_init() and module_exit()). */
int  dos64_ntfs_module_init(void);
void dos64_ntfs_module_exit(void);

/** The file system type the driver registered. */
extern struct file_system_type *dos64_ntfs_fs_type;

#endif