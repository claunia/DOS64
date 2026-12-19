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
 * @file zip.h
 * @brief ZIP archives, as packages are: written with Zstandard (method 93), read with Zstandard, deflate (method 8),
 * as FreeDOS's packages are, or stored (method 0).
 *
 * Names are DOS paths, with backslashes, from the archive's root; the archive keeps them with slashes, in UTF-8 when
 * they are not ASCII (bit 11 of the flags). The archive is reached through read and write callbacks at offsets, on a
 * file or in memory. ZIP64 is not read nor written: a package holds less than 4 GiB and 65535 files.
 */

#ifndef DOS64_PKG_ZIP_H
#define DOS64_PKG_ZIP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define PKG_ZIP_STORED  0
#define PKG_ZIP_DEFLATE 8
#define PKG_ZIP_ZSTD    93

/// The longest name an entry may have, in bytes of UTF-8 with its terminator.
#define PKG_ZIP_NAME_MAX 512

    typedef enum
    {
        PKG_ZIP_OK,
        PKG_ZIP_IO_ERROR,     ///< A callback failed.
        PKG_ZIP_NOT_ZIP,      ///< No end of central directory record.
        PKG_ZIP_CORRUPT,      ///< A record is inconsistent, or the data does not decompress.
        PKG_ZIP_UNSUPPORTED,  ///< ZIP64, encryption, several disks, or another compression method.
        PKG_ZIP_BAD_CRC,      ///< The data decompressed does not match its CRC-32.
        PKG_ZIP_NO_MEMORY,
        PKG_ZIP_STOPPED  ///< A callback asked to stop.
    } pkg_zip_status;

    /** Reads @p size bytes at @p offset; false when they cannot all be read. */
    typedef bool (*pkg_zip_read)(void *context, uint64_t offset, void *buffer, size_t size);

    /** Writes @p size bytes at @p offset; false on an error. */
    typedef bool (*pkg_zip_write)(void *context, uint64_t offset, const void *buffer, size_t size);

    /** Takes the next @p size bytes of an entry's data, as they are decompressed; false stops. */
    typedef bool (*pkg_zip_sink)(void *context, const void *data, size_t size);

    /** Gives up to @p size bytes of a file to add, @p done of them, 0 at its end; false on an error. */
    typedef bool (*pkg_zip_source)(void *context, void *buffer, size_t size, size_t *done);

    /** A local date and time, as a ZIP's entries keep them, to two seconds. */
    typedef struct
    {
        uint16_t year;
        uint8_t  month, day, hour, minute, second;
    } pkg_zip_time;

    /** One entry of an archive. */
    typedef struct
    {
        char         name[PKG_ZIP_NAME_MAX];  ///< With backslashes; a directory's ends with one.
        bool         directory;
        uint16_t     method;
        uint32_t     crc32;
        uint64_t     compressed, size;
        uint64_t     local;       ///< Where its local header is.
        uint8_t      attributes;  ///< DOS's, from the external attributes when the archive was made on DOS.
        pkg_zip_time time;
    } pkg_zip_entry;

    /** An archive opened to read: its central directory. */
    typedef struct
    {
        pkg_zip_read   read;
        void          *context;
        uint64_t       size;
        uint32_t       count;
        pkg_zip_entry *entries;  ///< From malloc.
    } pkg_zip;

    /** Reads the central directory of the archive of @p size bytes that @p read reaches. */
    pkg_zip_status pkg_zip_open(pkg_zip *zip, pkg_zip_read read, void *context, uint64_t size);

    void pkg_zip_close(pkg_zip *zip);

    /** The entry named @p name, its case ignored in ASCII, and either separator; NULL when there is none. */
    const pkg_zip_entry *pkg_zip_find(const pkg_zip *zip, const char *name);

    /** Decompresses an entry to @p sink, checking its CRC-32. */
    pkg_zip_status pkg_zip_extract(const pkg_zip *zip, const pkg_zip_entry *entry, pkg_zip_sink sink, void *context);

    /** Decompresses a small entry to memory from malloc, with a zero after it; NULL when it fails or is too big. */
    char *pkg_zip_extract_text(const pkg_zip *zip, const pkg_zip_entry *entry, size_t most, pkg_zip_status *status);

    /** An archive being written. */
    typedef struct
    {
        pkg_zip_write  write;
        void          *context;
        int            level;  ///< Zstandard's level, 1 to 22.
        uint64_t       at;     ///< Where the next entry goes.
        uint32_t       count, capacity;
        pkg_zip_entry *entries;
        uint8_t       *in, *out;  ///< Buffers.
    } pkg_zip_writer;

    /** Starts an archive at offset 0 of what @p write reaches, compressing with Zstandard's @p level. */
    pkg_zip_status pkg_zip_create(pkg_zip_writer *writer, pkg_zip_write write, void *context, int level);

    /** Adds a file, whose data @p source gives, or with @p source NULL a directory. */
    pkg_zip_status pkg_zip_add(pkg_zip_writer *writer, const char *name, uint8_t attributes, const pkg_zip_time *time,
                               pkg_zip_source source, void *context);

    /** Writes the central directory and ends the archive; its size in @p size. Frees the writer either way. */
    pkg_zip_status pkg_zip_finish(pkg_zip_writer *writer, uint64_t *size);

    /** Frees a writer without finishing it. */
    void pkg_zip_abandon(pkg_zip_writer *writer);

    /** A sentence telling what @p status means. */
    const char *pkg_zip_message(pkg_zip_status status);

    /**
     * Decompresses gzip's @p data, as a FreeDOS repository's index.gz, into a string from malloc, its length in
     * @p out_size when not NULL; NULL when it is not gzip, is damaged or decompresses to more than @p most bytes.
     */
    char *pkg_gunzip(const void *data, size_t size, size_t most, size_t *out_size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_PKG_ZIP_H