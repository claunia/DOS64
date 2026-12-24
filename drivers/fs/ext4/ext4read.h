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
 * @file ext4read.h
 * @brief A read-only reader of ext2, ext3 and ext4 volumes over lwext4, from a function that reads sectors.
 *
 * The reader mounts a volume read-only, looks up paths, lists directories with each entry's names, type, size and
 * times, and reads files and symbolic links. lwext4 reads the superblock, block groups, inodes, extents and indirect
 * blocks, keeps its block cache and replays the journal; the reader walks directories itself, and reads what lwext4
 * does not: data inline in an inode, files and directories alike.
 *
 * Nothing is ever written to the volume. Every write lwext4 makes goes to memory, where the sectors it wrote are read
 * back from: so a volume not cleanly unmounted, whose journal holds transactions not yet written to their places, has
 * its journal replayed in memory as it is mounted, and is read as it was last.
 *
 * Memory comes from ext4_user_calloc() and ext4_user_free(), which the reader's user defines, as lwext4 is built to
 * take its memory from them. A volume is used by one caller at a time.
 */

#ifndef DOS64_EXT4_EXT4READ_H
#define DOS64_EXT4_EXT4READ_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** What the functions return: EXT4R_OK, or a negative code. */
    enum
    {
        EXT4R_OK            = 0,
        EXT4R_E_IO          = -1,   ///< The sector reader failed
        EXT4R_E_NOT_EXT     = -2,   ///< Not an ext2, ext3 or ext4 volume
        EXT4R_E_UNSUPPORTED = -3,   ///< A feature the volume needs that the reader lacks, or an external journal
        EXT4R_E_CORRUPT     = -4,   ///< A structure of the volume is damaged
        EXT4R_E_NOT_FOUND   = -5,   ///< No such file or directory
        EXT4R_E_NOT_DIR     = -6,   ///< A directory was needed
        EXT4R_E_IS_DIR      = -7,   ///< A directory, where a file or a link was needed
        EXT4R_E_NO_MEMORY   = -8,   ///< Out of memory
        EXT4R_E_LOOP        = -9,   ///< Too many symbolic links in a path
        EXT4R_E_INVALID     = -10,  ///< A wrong argument
        EXT4R_E_ENCRYPTED   = -11,  ///< The file or directory is encrypted
    };

    /** What an inode is. */
    enum
    {
        EXT4R_FILE      = 1,
        EXT4R_DIRECTORY = 2,
        EXT4R_SYMLINK   = 3,
        EXT4R_OTHER     = 4,  ///< A device, a FIFO or a socket
    };

    /** The root directory's inode. */
#define EXT4R_ROOT 2

    /** ext4r_lookup()'s flag: a symbolic link at the end of the path is followed, as those before it always are. */
#define EXT4R_FOLLOW 0x0001

    /** The longest name of a directory entry. */
#define EXT4R_NAME_MAX 255

    /**
     * Reads @p count sectors from sector @p sector of the volume into @p buffer: 0, or nonzero when it cannot.
     */
    typedef int (*ext4r_read_sectors)(void *context, uint64_t sector, uint32_t count, void *buffer);

    /** A time: seconds since 1970-01-01 00:00 UTC, and nanoseconds. */
    typedef struct
    {
        int64_t  seconds;
        uint32_t nanoseconds;
    } ext4r_time;

    /** What an inode says of itself. */
    typedef struct
    {
        uint32_t   inode;
        uint8_t    type;   ///< EXT4R_FILE, EXT4R_DIRECTORY, EXT4R_SYMLINK or EXT4R_OTHER
        uint16_t   mode;   ///< Unix's type and permission bits
        uint32_t   flags;  ///< The inode's flags, EXT4_INODE_FLAG_*
        uint32_t   links;  ///< Hard links to it
        uint32_t   uid, gid;
        uint64_t   size;         ///< Bytes; a symbolic link's target's length
        ext4r_time modified;     ///< Contents changed
        ext4r_time accessed;     ///< Last read
        ext4r_time changed;      ///< Inode changed
        ext4r_time created;      ///< Created, when has_created
        bool       has_created;  ///< The inode is large enough to keep its creation time
    } ext4r_stat;

    /** A directory entry. */
    typedef struct
    {
        ext4r_stat stat;
        uint8_t    length;                    ///< The name's length in bytes
        char       name[EXT4R_NAME_MAX + 1];  ///< As the directory keeps it, UTF-8 by convention, NUL-terminated
    } ext4r_entry;

    /** The volume's geometry and identity. */
    typedef struct
    {
        uint32_t block_size;
        uint64_t blocks, free_blocks;
        uint32_t inodes, free_inodes;
        char     label[17];  ///< NUL-terminated
        uint8_t  uuid[16];
        uint32_t compat, incompat, ro_compat;  ///< The superblock's feature sets
        bool     replayed;                     ///< Its journal was replayed in memory as it was mounted
    } ext4r_info;

    typedef struct ext4r_volume ext4r_volume;

    /**
     * Mounts the volume read-only, which @p read reads in sectors of @p sector_size bytes, @p sectors of them,
     * replaying its journal in memory if it was not cleanly unmounted. Refused, EXT4R_E_UNSUPPORTED, only for an
     * incompatible feature the reader cannot read through, never for a read-only compatible one.
     */
    int ext4r_mount(ext4r_read_sectors read, void *context, uint32_t sector_size, uint64_t sectors,
                    ext4r_volume **volume);

    /** Unmounts the volume, freeing it and everything replayed. */
    void ext4r_unmount(ext4r_volume *volume);

    /** The volume's geometry, label and features. */
    int ext4r_get_info(ext4r_volume *volume, ext4r_info *info);

    /** What inode @p inode says of itself. */
    int ext4r_stat_inode(ext4r_volume *volume, uint32_t inode, ext4r_stat *stat);

    /**
     * Looks up @p path, its names separated by '/' or '\\', from the root directory, compared as bytes. Symbolic links
     * are followed in the directories on the way, and at its end with EXT4R_FOLLOW; "." and ".." are as the directories
     * have them.
     */
    int ext4r_lookup(ext4r_volume *volume, const char *path, unsigned flags, ext4r_stat *stat);

    /** Looks up the name @p name, @p length bytes, in directory @p directory, not following a symbolic link. */
    int ext4r_find(ext4r_volume *volume, uint32_t directory, const char *name, size_t length, ext4r_stat *stat);

    /**
     * The entry of directory @p directory at @p position, which starts at 0 and which each call moves past the entry
     * it gives: 1 and the entry, 0 at the end, or a negative code. "." and ".." are given too, first.
     */
    int ext4r_next(ext4r_volume *volume, uint32_t directory, uint64_t *position, ext4r_entry *entry);

    /**
     * Reads up to @p bytes bytes of file or symbolic link @p inode from @p offset: how many in @p done, fewer at its
     * end. Holes and unwritten extents read as zeros.
     */
    int ext4r_read(ext4r_volume *volume, uint32_t inode, uint64_t offset, void *buffer, size_t bytes, size_t *done);

    /** The target of symbolic link @p inode, NUL-terminated in @p buffer of @p size bytes: its length, or a code. */
    int ext4r_readlink(ext4r_volume *volume, uint32_t inode, char *buffer, size_t size);

#ifdef __cplusplus
}
#endif

#endif