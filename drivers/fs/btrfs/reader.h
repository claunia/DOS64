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
 * @file reader.h
 * @brief DOS64's btrfs reader: a read-only btrfs volume over one or several devices, on GRUB's btrfs driver.
 *
 * The reader mounts a volume from the devices it is given, each read through a callback in sectors, looks up paths,
 * lists directories with their entries' names, attributes, sizes and times, and reads files. GRUB's driver does the
 * work: its trees, chunks, RAID profiles, subvolumes and compressed extents (zlib, LZO, Zstandard). It knows nothing
 * of drive letters, code pages or 8.3 names, which are its driver's.
 *
 * Paths use '/' between their names, which are the bytes btrfs keeps (UTF-8 on Linux), compared exactly: btrfs's
 * names are case sensitive. Symbolic links met in a path are followed; listing a directory gives them as they are.
 *
 * Subvolumes: the volume's root is its default subvolume, the one `btrfs subvolume set-default` chose (the top level
 * when none was chosen), unless the mount names another by its ID (5 for the top level). Subvolumes nested in the
 * root's tree are directories in it, as Linux shows them; those outside it are reached by mounting with their ID.
 *
 * Only one call into the reader runs at a time, for all its volumes together: GRUB keeps its last error in a global.
 * Nothing is ever written to the devices.
 */

#ifndef DOS64_BTRFS_READER_H
#define DOS64_BTRFS_READER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** What a call of the reader ended with. */
    typedef enum
    {
        BTRFS_OK = 0,
        BTRFS_END,            ///< No more entries in the directory.
        BTRFS_NOT_BTRFS,      ///< The device holds no btrfs volume.
        BTRFS_NOT_FOUND,      ///< No such file or directory, or a loop of symbolic links.
        BTRFS_NOT_DIRECTORY,  ///< A name in the path, or the directory listed, is not a directory.
        BTRFS_NOT_FILE,       ///< What was read is not a regular file.
        BTRFS_IO_ERROR,       ///< A device failed to read, or one the data is on is missing.
        BTRFS_CORRUPT,        ///< The volume's structures are damaged.
        BTRFS_NO_MEMORY,      ///< The reader ran out of memory.
        BTRFS_UNSUPPORTED,    ///< Something the reader cannot read: an encrypted or unknown extent, sector size, ...
        BTRFS_INVALID         ///< A wrong argument.
    } btrfs_status;

    /** One device of a volume, read in sectors of @c sector_size bytes (512, 1024, 2048 or 4096). */
    typedef struct
    {
        /** Reads @p count sectors from @p sector into @p buffer; returns 0, or nonzero when the device fails. */
        int (*read)(void *context, uint64_t sector, uint32_t count, void *buffer);
        void    *context;
        uint64_t sectors;
        uint32_t sector_size;
    } btrfs_device;

    /** What the mount is asked for. */
    typedef struct
    {
        /** The subvolume shown as the root, by its ID: 0 for the default one, 5 for the top level. */
        uint64_t subvolume;
    } btrfs_options;

    /** What a node is. */
    typedef enum
    {
        BTRFS_TYPE_OTHER = 0,  ///< A device, a FIFO or a socket.
        BTRFS_TYPE_FILE,
        BTRFS_TYPE_DIRECTORY,
        BTRFS_TYPE_SYMLINK
    } btrfs_type;

    /** DOS's attributes the reader gives a node, with the values DOS gives them. */
#define BTRFS_ATTR_READ_ONLY 0x01  ///< None of the owner, the group and others may write it.
#define BTRFS_ATTR_HIDDEN    0x02  ///< Its name begins with a dot.
#define BTRFS_ATTR_DIRECTORY 0x10

    /** A time as btrfs keeps it: seconds since 1970-01-01 00:00 UTC, and nanoseconds. */
    typedef struct
    {
        int64_t  seconds;
        uint32_t nanoseconds;
    } btrfs_time;

    /** A file, a directory or another node: where it is, and its inode's information. */
    typedef struct
    {
        uint64_t   tree;   ///< The logical address of its subvolume's tree.
        uint64_t   inode;  ///< Its inode's number in that tree.
        btrfs_type type;
        uint8_t    attributes;  ///< BTRFS_ATTR_*.
        uint32_t   mode;        ///< Its Unix mode: type and permissions.
        uint32_t   links;
        uint32_t   uid;
        uint32_t   gid;
        uint64_t   size;   ///< Its size in bytes; a symbolic link's is its target's length.
        uint64_t   bytes;  ///< The bytes it takes on the disks.
        btrfs_time accessed;
        btrfs_time modified;
        btrfs_time changed;  ///< When its inode last changed.
        btrfs_time created;  ///< Zero when the volume does not keep it.
    } btrfs_node;

    /** An entry of a directory. */
    typedef struct
    {
        char       name[256];  ///< NUL-terminated.
        uint16_t   length;     ///< The name's length in bytes, 1 to 255.
        uint64_t   subvolume;  ///< The ID of the subvolume whose root directory the entry is, 0 for any other entry.
        btrfs_node node;
    } btrfs_entry;

    /** The volume's information. */
    typedef struct
    {
        char     label[256];  ///< NUL-terminated, empty when it has none.
        uint8_t  uuid[16];
        uint64_t generation;
        uint64_t total_bytes;  ///< Of all its devices.
        uint64_t used_bytes;
        uint32_t sector_size;
        uint32_t node_size;
        uint64_t devices;            ///< How many devices it has, found or not.
        uint64_t default_subvolume;  ///< The default subvolume's ID.
        uint64_t subvolume;          ///< The ID of the subvolume shown as the root.
    } btrfs_info;

    typedef struct btrfs_volume btrfs_volume;

    /** Supplied by the program the reader is linked into: the memory for the reader, its volumes and GRUB's code. */
    void *btrfs_allocate(size_t size);
    void  btrfs_free(void *pointer);

    /**
     * Mounts the volume on @p devices, @p count of them. The first is the one probed; the others are the volume's
     * other devices, in any order, and devices of other volumes among them are ignored. A device missing from a
     * volume over several is only an error when what is read is on it alone, and is looked for again among them at
     * each such read: one whose reads fail at first may come later. @p options may be NULL.
     */
    btrfs_status btrfs_mount(const btrfs_device *devices, unsigned count, const btrfs_options *options,
                             btrfs_volume **volume);

    void btrfs_unmount(btrfs_volume *volume);

    void btrfs_get_info(const btrfs_volume *volume, btrfs_info *info);

    /** Finds @p path, from the root, following symbolic links; "" and "/" are the root. */
    btrfs_status btrfs_lookup(btrfs_volume *volume, const char *path, btrfs_node *node);

    /**
     * Finds @p path from @p directory, following symbolic links: a relative path, as a symbolic link's target in that
     * directory, from it, and one beginning with '/' from the root; "" is the directory itself.
     */
    btrfs_status btrfs_lookup_from(btrfs_volume *volume, const btrfs_node *directory, const char *path,
                                   btrfs_node *node);

    /**
     * Gives the entry of @p directory that follows @p cursor, which starts at 0, and moves it past it: BTRFS_END when
     * there is no other. The entries come in the order they were made in, without "." and "..".
     */
    btrfs_status btrfs_list(btrfs_volume *volume, const btrfs_node *directory, uint64_t *cursor, btrfs_entry *entry);

    /**
     * Reads up to @p length bytes of @p file from @p offset into @p buffer, and says in @p done how many it read:
     * fewer only at the file's end. Holes read as zeros.
     */
    btrfs_status btrfs_read(btrfs_volume *volume, const btrfs_node *file, uint64_t offset, void *buffer, size_t length,
                            size_t *done);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_BTRFS_READER_H