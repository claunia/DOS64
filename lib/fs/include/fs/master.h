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
 * @file master.h
 * @brief Writing ISO9660 images: the primary tree, Joliet, Rock Ridge and El Torito.
 *
 * The caller builds a tree of directories and files in memory, files giving their contents through a read callback,
 * then writes the image in one pass of 2048-byte blocks. The primary tree has level 1 names (8.3, d-characters only)
 * made unique with numeric tails; Joliet names keep up to 103 UCS-2 characters; Rock Ridge names keep the whole name.
 * Files must be smaller than 4 GiB.
 */

#ifndef DOS64_FS_MASTER_H
#define DOS64_FS_MASTER_H

#include <fs/fs.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct fs_iso_tree fs_iso_tree;
    typedef struct fs_iso_node fs_iso_node;

    /** Reads @p length bytes of a file from @p offset. */
    typedef bool (*fs_iso_reader)(void *context, uint64_t offset, void *buffer, size_t length);

    /** How the image is written. */
    typedef struct
    {
        const char *volume_id;   ///< Up to 32 characters; upper case d-characters in the primary descriptor.
        bool        joliet;      ///< Adds a Joliet tree.
        bool        rock_ridge;  ///< Adds Rock Ridge entries to the primary tree.
        fs_time     time;        ///< For every date of the image.

        /** A hidden file of the tree to boot from on UEFI through El Torito, without emulation; NULL for none. */
        const fs_iso_node *efi_boot;

        /** Writes 2048-byte blocks; they come in order, from block 0 to the end. */
        bool (*write)(void *context, uint64_t block, uint32_t count, const void *data);
        void *context;
    } fs_iso_options;

    /** Starts an empty tree. Its memory comes from @p allocate and goes back through @p free. */
    fs_iso_tree *fs_iso_tree_new(void *(*allocate)(size_t), void (*free)(void *));

    void fs_iso_tree_free(fs_iso_tree *tree);

    fs_iso_node *fs_iso_root(fs_iso_tree *tree);

    /** Adds a directory; NULL when memory runs out or the name is empty. */
    fs_iso_node *fs_iso_add_directory(fs_iso_tree *tree, fs_iso_node *parent, const char *name);

    /**
     * Adds a file of @p size bytes whose contents @p read gives. A hidden file has data but no directory entry, as an
     * El Torito boot image may.
     */
    fs_iso_node *fs_iso_add_file(fs_iso_tree *tree, fs_iso_node *parent, const char *name, uint64_t size,
                                 fs_iso_reader read, void *context, bool hidden);

    /** Lays out and writes the image. Returns FS_UNSUPPORTED for files of 4 GiB or more. */
    fs_status fs_iso_write(fs_iso_tree *tree, const fs_iso_options *options);

    /** The size of the image fs_iso_write() writes, in 2048-byte blocks, or 0 when it cannot be written. */
    uint64_t fs_iso_size(fs_iso_tree *tree, const fs_iso_options *options);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_FS_MASTER_H