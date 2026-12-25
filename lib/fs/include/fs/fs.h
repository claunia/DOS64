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
 * @file fs.h
 * @brief The filesystem driver interface.
 *
 * Each filesystem (FAT, exFAT, ISO9660) implements an fs_driver. A volume is mounted on an fs_device, which gives
 * sector access, memory and the code page, so the drivers run in the kernel, the loader, host tools and tests alike.
 * Directory entries carry what a driver needs to find them again, so the caller keeps no other state between calls.
 * Names are UTF-8.
 */

#ifndef DOS64_FS_FS_H
#define DOS64_FS_FS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <fs/names.h>
#include <nls/codepage.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define FS_NAME_MAX 768  ///< Bytes of a UTF-8 long name with its terminator: 255 UTF-16 units, 3 bytes each at most.

    typedef enum
    {
        FS_OK = 0,
        FS_END,     ///< No more directory entries.
        FS_NOT_FS,  ///< Mount: the volume does not hold this filesystem.
        FS_IO_ERROR,
        FS_CORRUPT,  ///< The filesystem's structures are inconsistent.
        FS_NOT_FOUND,
        FS_NOT_DIRECTORY,
        FS_IS_DIRECTORY,
        FS_EXISTS,
        FS_NOT_EMPTY,
        FS_NO_SPACE,
        FS_READ_ONLY,  ///< The volume, or the entry, cannot be changed.
        FS_NAME_INVALID,
        FS_NO_MEMORY,
        FS_UNSUPPORTED,
        FS_NOT_READY,          ///< The drive has no media in it.
        FS_LOCKED,             ///< The volume is locked by a program, or has files open and cannot be locked.
        FS_BAD_PASSWORD,       ///< The entry has a password, which was not given (D239).
        FS_SHARING_VIOLATION,  ///< Another open of the file, as a server's other client's, keeps it from this one.
        FS_LOCK_VIOLATION      ///< Another has the bytes locked, or the range to unlock was not locked.
    } fs_status;

/// file_open_shared's access, and what it lets other opens of the file do.
#define FS_OPEN_READ   0x01
#define FS_OPEN_WRITE  0x02
#define FS_SHARE_READ  0x01
#define FS_SHARE_WRITE 0x02

/// DOS attributes.
#define FS_ATTR_READ_ONLY 0x01
#define FS_ATTR_HIDDEN    0x02
#define FS_ATTR_SYSTEM    0x04
#define FS_ATTR_VOLUME    0x08
#define FS_ATTR_DIRECTORY 0x10
#define FS_ATTR_ARCHIVE   0x20

    /** A local date and time. Zero year means unknown. */
    typedef struct
    {
        uint16_t year;
        uint8_t  month;
        uint8_t  day;
        uint8_t  hour;
        uint8_t  minute;
        uint8_t  second;
        uint8_t  hundredths;
    } fs_time;

    /** What a filesystem is mounted on. */
    typedef struct
    {
        uint32_t sector_size;
        uint64_t sectors;
        bool     read_only;
        bool (*read)(void *context, uint64_t sector, uint32_t count, void *buffer);
        bool (*write)(void *context, uint64_t sector, uint32_t count, const void *buffer);
        void *context;

        void *(*allocate)(size_t size);
        void (*free)(void *pointer);

        /**
         * The OEM code page short names and FAT labels are read and written in; NULL means 437. Short names are kept
         * as bytes, which this code page gives characters to (D052).
         */
        const nls_codepage *codepage;

        /** The current time, for new and changed entries; may be NULL. */
        void (*now)(fs_time *time);
    } fs_device;

    /** A file or directory found in a directory. */
    typedef struct
    {
        char     name[FS_NAME_MAX];          ///< Long name, or the short name when there is none.
        char     short_name[FS_SHORT_UTF8];  ///< 8.3 name, empty on filesystems without them.
        uint8_t  attributes;
        uint64_t size;
        fs_time  created;
        fs_time  modified;
        fs_time  accessed;

        /// DR-DOS's password on FAT12 and FAT16 (D238): the rights word, 0 without a password, and the hash. The
        /// hidden attribute that marks such an entry for other DOSes is not in @c attributes.
        uint16_t drdos_rights;
        uint16_t drdos_hash;

        // Where the driver finds the entry again.
        uint64_t id;        ///< The object, such as its first cluster.
        uint64_t parent;    ///< The id of the directory holding it.
        uint64_t position;  ///< Where its entry is in that directory.
    } fs_entry;

    typedef struct
    {
        char     type[16];   ///< "FAT12", "FAT16", "FAT32", "exFAT", "ISO9660", "High Sierra", "CD-i".
        char     label[64];  ///< Volume label, UTF-8; empty when there is none.
        uint32_t serial;
        uint32_t cluster_size;
        uint64_t clusters;
        uint64_t free_clusters;
    } fs_volume_info;

    typedef struct fs_driver fs_driver;
    typedef struct fs_dir    fs_dir;
    typedef struct fs_file   fs_file;

    /** Every driver's volume starts with this. */
    typedef struct
    {
        const fs_driver *driver;
        fs_device        device;
    } fs_volume;

    /** A run of a file's sectors on its device, consecutive. */
    typedef struct
    {
        uint64_t sector;  ///< The first, on the device.
        uint64_t count;
    } fs_extent;

    /** A filesystem's operations. Read-only filesystems leave the operations that change things NULL. */
    struct fs_driver
    {
        const char *name;

        fs_status (*mount)(const fs_device *device, fs_volume **volume);
        void (*unmount)(fs_volume *volume);
        fs_status (*info)(fs_volume *volume, fs_volume_info *info);

        /** The root directory, as an entry to open. */
        fs_status (*root)(fs_volume *volume, fs_entry *entry);

        /**
         * Lists a directory. "." and ".." are returned as they are on disk, except in the root directory, which shows
         * none as on DOS; volume labels are not returned.
         */
        fs_status (*dir_open)(fs_volume *volume, const fs_entry *directory, fs_dir **dir);
        fs_status (*dir_read)(fs_dir *dir, fs_entry *entry);
        void (*dir_close)(fs_dir *dir);

        fs_status (*file_open)(fs_volume *volume, const fs_entry *entry, fs_file **file);
        fs_status (*file_read)(fs_file *file, uint64_t offset, void *buffer, size_t length, size_t *done);
        fs_status (*file_write)(fs_file *file, uint64_t offset, const void *buffer, size_t length, size_t *done);
        fs_status (*file_truncate)(fs_file *file, uint64_t size);
        void (*file_close)(fs_file *file);

        /** Creates a file, or a directory when @p attributes has FS_ATTR_DIRECTORY. */
        fs_status (*create)(fs_volume *volume, const fs_entry *directory, const char *name, uint8_t attributes,
                            fs_entry *created);
        /** Removes a file or an empty directory. */
        fs_status (*remove)(fs_volume *volume, const fs_entry *entry);
        fs_status (*rename)(fs_volume *volume, const fs_entry *entry, const fs_entry *directory, const char *name,
                            fs_entry *renamed);
        fs_status (*set_attributes)(fs_volume *volume, const fs_entry *entry, uint8_t attributes);
        fs_status (*set_times)(fs_volume *volume, const fs_entry *entry, const fs_time *created,
                               const fs_time *modified, const fs_time *accessed);
        /** Sets the volume label, UTF-8; an empty label removes it. */
        fs_status (*set_label)(fs_volume *volume, const char *label);
        fs_status (*set_serial)(fs_volume *volume, uint32_t serial);
        /** Writes what the driver keeps in memory, such as the FAT32 free cluster count. Unmounting does not. */
        fs_status (*flush)(fs_volume *volume);

        /**
         * Where an open file's data is on the device: its runs of sectors, in the file's order, from its @p first th
         * run, at most @p max of them in @p out and how many in @p count; fewer than @p max when they end. NULL on
         * filesystems that cannot tell.
         */
        fs_status (*file_extents)(fs_file *file, size_t first, fs_extent *out, size_t max, size_t *count);

        /**
         * Gives an entry DR-DOS's password, as DR DOS 6 wrote it on FAT12 and FAT16 (D238): @p rights, with its hidden
         * mark, and @p hash; rights 0 removes it. FS_UNSUPPORTED on volumes that cannot hold it, such as FAT32's. With
         * a NULL @p entry, only tells whether the volume can.
         */
        fs_status (*set_drdos_password)(fs_volume *volume, const fs_entry *entry, uint16_t hash, uint16_t rights);

        /**
         * Opens a file for a program, for @p access (FS_OPEN_*), letting other opens do @p sharing (FS_SHARE_*), on
         * filesystems that others share, such as a server's: FS_SHARING_VIOLATION when they keep it out. NULL where
         * DOS64's own sharing check is enough, and file_open is used.
         */
        fs_status (*file_open_shared)(fs_volume *volume, const fs_entry *entry, unsigned access, unsigned sharing,
                                      fs_file **file);

        /**
         * Locks @p length bytes of an open file from @p start for the others that share the filesystem, or unlocks
         * a range locked before, exactly, when @p lock is false: FS_LOCK_VIOLATION when it cannot. NULL where DOS64's
         * own locks are enough.
         */
        fs_status (*file_lock)(fs_file *file, uint64_t start, uint64_t length, bool lock);

        /**
         * Commits an open file: its entry becomes what the file is now, as closing it would make it (its size, its
         * clusters, its modification time and its archive mark), so that another open of the file finds what was
         * written; on a server, what the server keeps of the file is written and what the volume kept of its
         * directory forgotten. The file stays open. NULL where the entry is always the file's.
         */
        fs_status (*file_commit)(fs_file *file);
    };

    /** A short English description of a status. */
    const char *fs_status_text(fs_status status);

    /** Mounts @p device with the first of @p drivers (a NULL-terminated list) that recognises it. */
    fs_status fs_mount(const fs_device *device, const fs_driver *const *drivers, fs_volume **volume);

    void fs_unmount(fs_volume *volume);

    /**
     * Sets the code page a mounted volume's short names and FAT label are read and written in from now on, as when
     * CHCP changes the active code page. Short names stay the bytes they are: the same bytes now read as other
     * characters, as on DOS. NULL means 437.
     */
    void fs_set_codepage(fs_volume *volume, const nls_codepage *codepage);

    /**
     * Finds @p name in a directory, comparing long and short names without regard to case. A name that is a valid 8.3
     * name also finds the entry whose short name has the same bytes once upper-cased in the volume's code page, as DOS
     * matched names.
     */
    fs_status fs_lookup(fs_volume *volume, const fs_entry *directory, const char *name, fs_entry *entry);

    /** Follows a path of components separated by backslashes from the root, such as "\DOS\EDIT.COM". */
    fs_status fs_walk(fs_volume *volume, const char *path, fs_entry *entry);

    /**
     * fs_walk, also writing the path with each name as the disk has it to @p named (@p size bytes): the long name, or
     * the short one when the path gave the short one. "\dos\edit.com" may give "\DOS\EDIT.COM".
     */
    fs_status fs_walk_named(fs_volume *volume, const char *path, fs_entry *entry, char *named, size_t size);

    /**
     * Rewrites @p path (as fs_walk takes it), whose names were written while the volume's code page was @p from, so
     * that it names the same entries in the code page the volume has now: a name given by its short name's bytes takes
     * the characters those bytes have now, and a long name stays as it is. A short name that the driver makes in the
     * code page rather than reads from the disk, which a code page changes, becomes the one the entry has now. Used for
     * the current directories when the code page changes. Writes the new path to @p out, @p size bytes.
     */
    fs_status fs_walk_recode(fs_volume *volume, const nls_codepage *from, const char *path, char *out, size_t size);

    /** The FAT filesystem driver: FAT12, FAT16 and FAT32 with VFAT long names. */
    extern const fs_driver fs_fat_driver;

    /** The CD filesystem driver, read only: ISO9660, with Joliet and Rock Ridge, High Sierra and CD-i. */
    extern const fs_driver fs_iso9660_driver;

    /** The exFAT filesystem driver. */
    extern const fs_driver fs_exfat_driver;

#ifdef __cplusplus
}
#endif

#endif  // DOS64_FS_FS_H