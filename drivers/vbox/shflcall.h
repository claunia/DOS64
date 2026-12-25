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
 * @file shflcall.h
 * @brief The calls of VirtualBox's shared folders service over HGCM (D400).
 *
 * Each function is one SHFL_FN_* call: it returns VirtualBox's status, VINF_SUCCESS (0) or more when it worked, a
 * VERR_* otherwise. Paths are UTF-8, below the mapped folder, with backslashes between their names, as the folder was
 * mapped with a backslash as its delimiter; the folder's root is "\".
 */

#ifndef DOS64_VBOX_SHFLCALL_H
#define DOS64_VBOX_SHFLCALL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hgcm.h"
#include "shfl.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define SHFL_PATH_MAX 1024  ///< Bytes of a path, UTF-8, at most.

    /** A client of the service. */
    typedef struct
    {
        vmmdev_link *link;
        uint32_t     client;  ///< HGCM's, 0 when not connected.
    } shfl_client;

    /** Connects to VBoxSharedFolders and asks for UTF-8 names. */
    int32_t shfl_connect(shfl_client *c, vmmdev_link *link);

    void shfl_disconnect(shfl_client *c);

    /**
     * The roots of the folders the host shares, at most @p max of them in @p roots, and in @p count how many there are;
     * with @p automount, only those it asks the guest to mount by itself.
     */
    int32_t shfl_query_mappings(shfl_client *c, bool automount, uint32_t *roots, uint32_t max, uint32_t *count);

    /** A root's folder name, UTF-8, in @p name. */
    int32_t shfl_query_map_name(shfl_client *c, uint32_t root, char *name, size_t size);

    /**
     * A root's folder name and the mount point the host suggests, such as "X:" ("" for none), and its SHFL_MIF_* flags:
     * VirtualBox 6.0 and later; VERR_NOT_IMPLEMENTED or VERR_INVALID_PARAMETER from older hosts.
     */
    int32_t shfl_query_map_info(shfl_client *c, uint32_t root, char *name, size_t name_size, char *mount_point,
                                size_t mount_size, uint64_t *flags);

    /** Maps the folder @p name, its paths delimited by backslashes, for its root. */
    int32_t shfl_map_folder(shfl_client *c, const char *name, bool case_sensitive, uint32_t *root);

    int32_t shfl_unmap_folder(shfl_client *c, uint32_t root);

    /** Opens, creates or looks up @p path as @p parms's flags say; parms->handle and parms->result tell what it did. */
    int32_t shfl_create(shfl_client *c, uint32_t root, const char *path, shfl_create_parms *parms);

    int32_t shfl_close(shfl_client *c, uint32_t root, uint64_t handle);

    /** Reads at most @p *length bytes, hgcm_capacity()'s at most, at @p offset; @p *length gets what was read. */
    int32_t shfl_read(shfl_client *c, uint32_t root, uint64_t handle, uint64_t offset, void *buffer, uint32_t *length);

    /** Writes @p *length bytes, hgcm_capacity()'s at most, at @p offset; @p *length gets what was written. */
    int32_t shfl_write(shfl_client *c, uint32_t root, uint64_t handle, uint64_t offset, const void *buffer,
                       uint32_t *length);

    /** Locks or unlocks (SHFL_LOCK_*) @p length bytes from @p offset. */
    int32_t shfl_lock(shfl_client *c, uint32_t root, uint64_t handle, uint64_t offset, uint64_t length, uint32_t flags);

    int32_t shfl_flush(shfl_client *c, uint32_t root, uint64_t handle);

    /**
     * Lists an open directory's next entries into @p buffer, @p *length bytes, shfl_dir_info each: @p *length gets the
     * bytes used, @p count the entries and @p more whether others follow. VERR_NO_MORE_FILES at the end.
     */
    int32_t shfl_list(shfl_client *c, uint32_t root, uint64_t handle, uint32_t flags, void *buffer, uint32_t *length,
                      uint32_t *count, bool *more);

    /** Gets or sets (SHFL_INFO_*) an open object's information in @p info, @p *length bytes. */
    int32_t shfl_information(shfl_client *c, uint32_t root, uint64_t handle, uint32_t flags, void *info,
                             uint32_t *length);

    int32_t shfl_remove(shfl_client *c, uint32_t root, const char *path, uint32_t flags);

    int32_t shfl_rename(shfl_client *c, uint32_t root, const char *from, const char *to, uint32_t flags);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_VBOX_SHFLCALL_H