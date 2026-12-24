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
 * @file ntfsread.h
 * @brief The NTFS reader: NTFS volumes read through Linux's NTFS driver, for NTFS.IFS.
 *
 * A small interface over the driver imported in third_party/linux-ntfs, so that the installable file system that
 * gives NTFS volumes their drive letters only translates its calls: mount a volume from a function that reads its
 * sectors, open a file or directory by its path, describe it, read its data, list a directory.
 *
 * The volume is never written: it is mounted read only, and the driver's write paths are never reached. Names are
 * UTF-8, the form of every name on the volume, compared without case as Windows compares them, through the volume's
 * own $UpCase table. Times are NTFS times, 100 ns units since 1 January 1601 UTC. Errors are negative values, the
 * NTFS_RD_E* below. The reader is not reentrant: one call at a time, for all volumes together.
 *
 * Read: files resident or not, sparse, compressed by NTFS (LZNT1) or by Windows' compact files (WOF: XPRESS 4K, 8K
 * and 16K, and LZX), directories of any size, with their long names. Symbolic links and junctions are followed, on
 * the volume: a link is what it names. Not read: encrypted files (EFS), the named streams of a file (only its unnamed
 * data), extended attributes, and the other reparse points, which are reported but not followed.
 */

#ifndef DOS64_NTFS_NTFSREAD_H
#define DOS64_NTFS_NTFSREAD_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** @name Errors */
    /**@{*/
#define NTFS_RD_ENOENT       (-2)  /**< No such file or directory. */
#define NTFS_RD_EIO          (-5)  /**< The device failed, or the volume is damaged. */
#define NTFS_RD_ENOMEM       (-12) /**< Out of memory. */
#define NTFS_RD_EACCES       (-13) /**< The file is encrypted. */
#define NTFS_RD_ENOTDIR      (-20) /**< A component of the path, or the directory to list, is not a directory. */
#define NTFS_RD_EISDIR       (-21) /**< The file to read is a directory. */
#define NTFS_RD_EINVAL       (-22) /**< Not an NTFS volume, or a bad argument. */
#define NTFS_RD_ENAMETOOLONG (-36) /**< A name longer than NTFS allows. */
#define NTFS_RD_EOPNOTSUPP   (-95) /**< Something of the volume the reader cannot read. */
    /**@}*/

    /** @name File attributes, NTFS's, of which the first ones are DOS's */
    /**@{*/
#define NTFS_RD_ATTR_READONLY   0x0001u
#define NTFS_RD_ATTR_HIDDEN     0x0002u
#define NTFS_RD_ATTR_SYSTEM     0x0004u
#define NTFS_RD_ATTR_DIRECTORY  0x0010u
#define NTFS_RD_ATTR_ARCHIVE    0x0020u
#define NTFS_RD_ATTR_SPARSE     0x0200u
#define NTFS_RD_ATTR_REPARSE    0x0400u
#define NTFS_RD_ATTR_COMPRESSED 0x0800u
#define NTFS_RD_ATTR_ENCRYPTED  0x4000u
    /**@}*/

    /** The services of the environment the reader runs in. */
    struct ntfs_rd_host
    {
        /** Allocates @p size bytes, or returns NULL. */
        void *(*alloc)(size_t size);
        /** Frees what alloc() gave. */
        void (*free)(void *p);
        /** Receives each message of the driver, or is NULL to discard them. */
        void (*log)(const char *message);
    };

    /** The volume to mount. */
    struct ntfs_rd_device
    {
        /** Reads @p count sectors from @p sector into @p buffer; returns 0, or nonzero when the device fails. */
        int (*read)(void *context, uint64_t sector, uint32_t count, void *buffer);
        /** Given to read(). */
        void    *context;
        /** The size of a sector in bytes: 512, 1024, 2048 or 4096. */
        uint32_t sector_size;
        /** The size of the volume in sectors. */
        uint64_t sectors;
    };

    /** A mounted volume. */
    struct ntfs_rd_volume;

    /** An open file or directory. */
    struct ntfs_rd_file;

    /** What describes a volume. */
    struct ntfs_rd_volume_info
    {
        char     label[3 * 128 + 1]; /**< The volume's label in UTF-8, empty when it has none. */
        uint64_t serial;             /**< The volume's serial number. */
        uint32_t cluster_size;       /**< The size of a cluster in bytes. */
        uint64_t clusters;           /**< The number of clusters of the volume. */
        uint64_t free_clusters;      /**< The number of clusters no file uses. */
        uint8_t  major_version;      /**< NTFS's version: 3.1 for every Windows since XP. */
        uint8_t  minor_version;
    };

    /** What describes a file or directory. */
    struct ntfs_rd_info
    {
        uint64_t mft_record; /**< The number of its MFT record, unique on the volume. */
        uint64_t size;       /**< Its size in bytes; 0 for a directory. */
        uint64_t allocated;  /**< The bytes it takes on the volume: less than its size when compressed or sparse. */
        uint32_t attributes; /**< Its NTFS_RD_ATTR_* attributes. */
        uint64_t creation;   /**< Its times, in NTFS time. */
        uint64_t last_write;
        uint64_t last_access;
        uint64_t mft_change; /**< When its MFT record last changed. */
    };

    /** One entry of a directory. */
    struct ntfs_rd_dirent
    {
        const char         *name;           /**< Its long name in UTF-8, ended by a NUL. */
        size_t              name_len;       /**< The length of the name in bytes. */
        const char         *short_name;     /**< Windows' short name of the long name in UTF-8, ended by a NUL: the
                                                 name of its DOS name space in this directory, or "" when it has none,
                                                 as when the long name is an 8.3 name or Windows made no short names. */
        size_t              short_name_len; /**< The length of the short name in bytes. */
        struct ntfs_rd_info info;           /**< What describes it. */
    };

    /**
     * Receives each entry of a directory listed by ntfs_rd_list().
     * @return 0 to go on, nonzero to stop the listing, which then returns that value.
     */
    typedef int (*ntfs_rd_dir_fn)(void *context, const struct ntfs_rd_dirent *entry);

    /** Prepares the reader; called once, before any other function. @return 0, or a negative error. */
    int ntfs_rd_init(const struct ntfs_rd_host *host);

    /** Frees what ntfs_rd_init() made, once every volume is unmounted. */
    void ntfs_rd_exit(void);

    /**
     * Mounts an NTFS volume, read only.
     * @return 0 with @p *volume set, or a negative error: NTFS_RD_EINVAL when the device holds no NTFS volume.
     */
    int ntfs_rd_mount(const struct ntfs_rd_device *device, struct ntfs_rd_volume **volume);

    /** Unmounts a volume. Its files must be closed first. */
    void ntfs_rd_unmount(struct ntfs_rd_volume *volume);

    /** Describes a volume. The first call counts its free clusters, reading its whole bitmap. */
    int ntfs_rd_volume_info(struct ntfs_rd_volume *volume, struct ntfs_rd_volume_info *info);

    /**
     * Gives a volume's label, in UTF-8 and cut to @p size bytes, and its serial number, without counting its free
     * clusters as the first ntfs_rd_volume_info() does: what telling volumes apart needs as each is mounted.
     */
    void ntfs_rd_volume_label(struct ntfs_rd_volume *volume, char *label, size_t size, uint64_t *serial);

    /**
     * Opens a file or directory.
     * @param path Its path from the root directory, in UTF-8, its names separated by backslashes or slashes; empty
     *             or a lone separator for the root directory. Names are compared without case; "." names are skipped
     *             and ".." names are refused, as the path must be canonical.
     *
     * Symbolic links and junctions on the way and at the end are followed, at most 40 for a path: a relative target
     * from the link's directory, an absolute one ("\??\C:\path", "C:\path" or "\path") from the volume's root,
     * whatever drive letter it names. A link to another volume or to nothing, a loop, and WSL's devices, FIFOs and
     * sockets are NTFS_RD_ENOENT.
     * @return 0 with @p *file set, or a negative error.
     */
    int ntfs_rd_open(struct ntfs_rd_volume *volume, const char *path, struct ntfs_rd_file **file);

    /** Closes a file or directory. */
    void ntfs_rd_close(struct ntfs_rd_file *file);

    /** Describes an open file or directory. */
    int ntfs_rd_stat(struct ntfs_rd_file *file, struct ntfs_rd_info *info);

    /**
     * Reads a file's data, decompressing it when it is compressed. Reading at or past its end reads nothing.
     * @param done Receives the number of bytes read.
     * @return 0, or a negative error.
     */
    int ntfs_rd_read(struct ntfs_rd_file *file, uint64_t offset, void *buffer, size_t length, size_t *done);

    /**
     * Lists a directory: every name of every file in it, in the order of the directory's index, without "." and
     * "..", and without NTFS's own files. The short names Windows gives files whose names are not 8.3 are not entries
     * of their own: each comes with its long name's entry. A symbolic link or junction is described as what it names,
     * followed as ntfs_rd_open() follows it, under its own names; one that ntfs_rd_open() cannot follow is left out.
     * @return 0, what @p fn returned to stop, or a negative error.
     */
    int ntfs_rd_list(struct ntfs_rd_file *dir, ntfs_rd_dir_fn fn, void *context);

#ifdef __cplusplus
}
#endif

#endif