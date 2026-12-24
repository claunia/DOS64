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
 * @file udf.h
 * @brief The UDF reader: a UDF volume read from sectors, through libudfread's volume and file structure layers.
 *
 * UDF 1.02 to 2.60, read-only: the anchors, the volume descriptor sequence, the four kinds of partition (physical,
 * sparable, virtual with its VAT, and the metadata partition of UDF 2.50 and 2.60), file entries and extended file
 * entries, directories, long names in OSTA's compressed Unicode, given as UTF-8, OSTA's MS-DOS names, attributes and
 * times. Logical blocks of 512 to 4096 bytes, on devices whose sectors are as large or smaller. UDF.IFS puts it on
 * DOS64's installable file system interface; the unit tests read images with it on the host.
 *
 * The program linking it gives udf_env_allocate(), udf_env_reallocate() and udf_env_free() (udfenv.h).
 */

#ifndef DOS64_UDF_UDF_H
#define DOS64_UDF_UDF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/** Bytes of a name in UTF-8 with its terminator: 254 bytes of a File Identifier take at most 508. */
#define UDFR_NAME_MAX 512
/** Bytes of an MS-DOS name, "NAME#CRC.EXT", with its terminator. */
#define UDFR_DOS_NAME 13

/** udfr_time's offset when the time was recorded without one. */
#define UDFR_NO_OFFSET (-2047)

/** MS-DOS attributes of an entry. */
#define UDFR_ATTR_READ_ONLY 0x01
#define UDFR_ATTR_HIDDEN    0x02
#define UDFR_ATTR_SYSTEM    0x04
#define UDFR_ATTR_DIRECTORY 0x10
#define UDFR_ATTR_ARCHIVE   0x20

    typedef enum
    {
        UDFR_OK = 0,
        UDFR_END,          ///< No more entries in a directory.
        UDFR_NOT_UDF,      ///< No UDF volume recognition sequence or anchor.
        UDFR_UNSUPPORTED,  ///< UDF, but not what the reader reads: a block size, a domain, a symbolic link.
        UDFR_CORRUPT,      ///< A structure is missing or does not check.
        UDFR_IO_ERROR,     ///< The device failed to read.
        UDFR_NO_MEMORY,
        UDFR_NOT_FOUND,
        UDFR_NOT_DIRECTORY,
        UDFR_IS_DIRECTORY,
        UDFR_INVALID,  ///< A wrong argument.
    } udfr_status;

    /** What the volume is read from. */
    typedef struct
    {
        uint32_t sector_size;  ///< 512, 1024, 2048 or 4096.
        uint64_t sectors;      ///< 0 when not known: then neither the last anchors nor a VAT can be found.
        bool (*read)(void *context, uint64_t sector, uint32_t count, void *buffer);
        void *context;

        /** Where libudfread's messages go, as printf() takes them; NULL for none. */
        int (*log)(void *context, const char *format, ...);
        void *log_context;
    } udfr_device;

    /** A time as recorded: the local time of the writer, and its offset from UTC. */
    typedef struct
    {
        uint16_t year;  ///< 0 when the time was not recorded.
        uint8_t  month;
        uint8_t  day;
        uint8_t  hour;
        uint8_t  minute;
        uint8_t  second;
        uint8_t  hundredths;
        int16_t  offset;  ///< Minutes east of UTC, or UDFR_NO_OFFSET.
    } udfr_time;

    /** A file or directory. */
    typedef struct
    {
        char      name[UDFR_NAME_MAX];      ///< Its File Identifier in UTF-8.
        char      dos_name[UDFR_DOS_NAME];  ///< OSTA's MS-DOS name of it (UDF 2.60 4.2.2.1.1), in ASCII.
        uint8_t   attributes;               ///< UDFR_ATTR_*.
        uint8_t   file_type;                ///< ECMA 167 4/14.6.6: 4 a directory, 5 a file, 12 a symbolic link.
        uint64_t  size;
        udfr_time created;  ///< Extended file entries only; else the modification time.
        udfr_time modified;
        udfr_time accessed;
        uint64_t  id;        ///< Where its file entry is: the partition reference number above bit 32, the block.
        uint32_t  position;  ///< Its index in its directory.
    } udfr_entry;

    typedef struct udfr_volume udfr_volume;
    typedef struct udfr_dir    udfr_dir;
    typedef struct udfr_file   udfr_file;

    /** Reads the UDF volume of @p device, which must last as long as the volume. */
    udfr_status udfr_mount(const udfr_device *device, udfr_volume **volume);
    void        udfr_unmount(udfr_volume *volume);

    /** The volume's identifier from its Primary Volume Descriptor, in UTF-8. */
    const char *udfr_label(const udfr_volume *volume);
    /** The UDF revision of its domain, as 0x0102 to 0x0260. */
    uint16_t    udfr_revision(const udfr_volume *volume);
    /** Its logical block size in bytes. */
    uint32_t    udfr_block_size(const udfr_volume *volume);
    /**
     * A number for the volume, for telling media apart: the two halves of the 16 hexadecimal digits that start its
     * Volume Set Identifier, exclusive-ored, or the identifier hashed when it does not start so.
     */
    uint32_t    udfr_serial(const udfr_volume *volume);

    /** The root directory. */
    udfr_status udfr_root(udfr_volume *volume, udfr_entry *entry);
    /**
     * The entry named @p name in @p directory: its File Identifier, compared as is, then ignoring case in ASCII and
     * Latin-1, then its MS-DOS name.
     */
    udfr_status udfr_lookup(udfr_volume *volume, const udfr_entry *directory, const char *name, udfr_entry *entry);
    /** The entry of @p path from the root, its names separated by backslashes or slashes. */
    udfr_status udfr_find(udfr_volume *volume, const char *path, udfr_entry *entry);

    /** Lists @p directory: udfr_dir_read() gives each entry in turn, then UDFR_END. */
    udfr_status udfr_dir_open(udfr_volume *volume, const udfr_entry *directory, udfr_dir **dir);
    udfr_status udfr_dir_read(udfr_dir *dir, udfr_entry *entry);
    /** Makes udfr_dir_read() give next the entry at @p position, an entry's udfr_entry.position. */
    void        udfr_dir_seek(udfr_dir *dir, uint32_t position);
    void        udfr_dir_close(udfr_dir *dir);

    /** Opens file @p entry to read it. */
    udfr_status udfr_open(udfr_volume *volume, const udfr_entry *entry, udfr_file **file);
    /** Reads up to @p bytes at @p offset, fewer at the end of the file; the number read in @p done. */
    udfr_status udfr_read(udfr_file *file, uint64_t offset, void *buffer, size_t bytes, size_t *done);
    void        udfr_close(udfr_file *file);

    /**
     * OSTA's MS-DOS name of a File Identifier of @p length UTF-16 units (UDF 2.60 4.2.2.1.1), in @p dos, at least
     * UDFR_DOS_NAME bytes. Characters outside ASCII count as ones MS-DOS cannot show.
     */
    void udfr_dos_name(const uint16_t *name, size_t length, char *dos);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_UDF_UDF_H