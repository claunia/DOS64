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
 * @file files.h
 * @brief What RBASIC's files and devices ask of the system they run on: a table of callbacks (D325).
 *
 * The runtime's statements for files (io/io.h) never call the system themselves. They call these callbacks, which the
 * program's entry fills with DOS64's calls (libdos64) and the unit tests with the host's, on a temporary directory.
 * Every callback returns one of QBasic's error numbers (common/errors.h), RB_OK when it did not fail, so that the
 * system's own errors become QBasic's where they happen: a missing file is RB_ERR_FILE_NOT_FOUND, a missing directory
 * RB_ERR_PATH_NOT_FOUND, a file or directory that cannot be used so RB_ERR_PATH_FILE_ACCESS, a lock or a sharing
 * conflict RB_ERR_PERMISSION_DENIED, a full disk RB_ERR_DISK_FULL, a name the system refuses RB_ERR_BAD_FILE_NAME.
 *
 * Paths are passed as the program gave them, NUL-terminated: the system resolves them against its current drive and
 * directory, and takes long names where it can.
 */

#ifndef RBASIC_IO_FILES_H
#define RBASIC_IO_FILES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/** What a file is opened for: RBIO_ACCESS_READ, RBIO_ACCESS_WRITE or both. */
#define RBIO_ACCESS_READ  0x01u
#define RBIO_ACCESS_WRITE 0x02u

    /** What opening does when the file does or does not exist. */
    typedef enum
    {
        RBIO_OPEN_EXISTING,  ///< Opens the file; RB_ERR_FILE_NOT_FOUND if there is none.
        RBIO_OPEN_ALWAYS,    ///< Opens the file, making it empty first if there is none.
        RBIO_CREATE,         ///< Makes the file anew, empty, whether or not it was there.
    } rbio_create;

    /** What other programs may do with the file while it is open: OPEN's SHARED and LOCK clauses. */
    typedef enum
    {
        RBIO_SHARE_COMPAT,      ///< No clause: as the system shares files by default.
        RBIO_SHARE_DENY_NONE,   ///< SHARED
        RBIO_SHARE_DENY_READ,   ///< LOCK READ
        RBIO_SHARE_DENY_WRITE,  ///< LOCK WRITE
        RBIO_SHARE_DENY_ALL,    ///< LOCK READ WRITE
    } rbio_share;

    /** An entry of a directory, as FILES lists it. */
    typedef struct
    {
        char     name[256];  ///< Its name, NUL-terminated, as the directory holds it.
        bool     directory;  ///< Whether it is a directory.
        uint64_t size;       ///< Its size in bytes.
    } rbio_dirent;

    /** A serial port's settings: the options of OPEN "COMn:", once checked. */
    typedef struct
    {
        uint32_t speed;   ///< Bits per second.
        char     parity;  ///< 'N', 'E', 'O', 'S' or 'M'.
        uint8_t  data;    ///< Data bits, 5 to 8.
        uint8_t  stop;    ///< Stop bits: 1 or 2.
        bool     rs;      ///< RS: do not raise RTS.
        bool     lf;      ///< LF: send a line feed after each carriage return.
        bool     asc;     ///< ASC: text, ^Z ends input, tabs expanded.
        bool     bin;     ///< BIN: binary, the default.
        uint32_t cs;      ///< CS: how long to wait for CTS, in milliseconds (1000 unless given).
        uint32_t ds;      ///< DS: how long to wait for DSR, in milliseconds (1000 unless given).
        uint32_t cd;      ///< CD: how long to wait for DCD, in milliseconds (0 unless given).
        uint32_t op;      ///< OP: how long OPEN waits for the lines, in milliseconds (0: ten times the longest).
        uint32_t rb;      ///< RB: the size of the receive buffer, in bytes (512 unless given).
        uint32_t tb;      ///< TB: the size of the transmit buffer, in bytes (512 unless given).
    } rbio_com_options;

    /** The callbacks, and the context each of them is given. A NULL callback fails with Advanced feature unavailable.
     */
    typedef struct
    {
        /* Files */

        /**
         * Opens a file: @p access is RBIO_ACCESS_*, @p create what to do whether it exists, @p share what others may
         * do. A directory is RB_ERR_PATH_FILE_ACCESS, as is a read-only file opened for writing.
         */
        int (*open)(void *ctx, const char *path, unsigned access, rbio_create create, rbio_share share, void **handle);
        int (*close)(void *ctx, void *handle);
        /** Reads up to @p len bytes at byte @p pos; fewer, or none, past the end of the file. */
        int (*read)(void *ctx, void *handle, uint64_t pos, void *buf, size_t len, size_t *got);
        /** Writes @p len bytes at byte @p pos, the file growing to hold them. */
        int (*write)(void *ctx, void *handle, uint64_t pos, const void *buf, size_t len);
        int (*size)(void *ctx, void *handle, uint64_t *size);
        /** Locks or unlocks @p len bytes from @p pos against other programs: LOCK and UNLOCK. */
        int (*lock)(void *ctx, void *handle, uint64_t pos, uint64_t len, bool lock);
        /**
         * Writes in @p out the path that names the file a path names, the same for every spelling of it (a drive and
         * every directory, in one case), so that the runtime can tell when two OPENs name one file.
         */
        int (*full_path)(void *ctx, const char *path, char *out, size_t size);

        /* Directories */

        /** Deletes a file, not a directory: RB_ERR_FILE_NOT_FOUND for a directory, as DOS answers. */
        int (*remove)(void *ctx, const char *path);
        /** Renames or moves a file or a directory: RB_ERR_FILE_ALREADY_EXISTS when the new name is taken. */
        int (*rename)(void *ctx, const char *from, const char *to);
        int (*mkdir)(void *ctx, const char *path);
        int (*rmdir)(void *ctx, const char *path);
        int (*chdir)(void *ctx, const char *path);
        /** The current directory of a drive (0 for the current drive, else 'A' to 'Z'), as "C:\DIR". */
        int (*getcwd)(void *ctx, char drive, char *out, size_t size);
        /** The free space of a drive, in bytes. */
        int (*free_space)(void *ctx, char drive, uint64_t *bytes);
        /**
         * Starts a search of a pattern with wildcards, directories included, and gives its first entry:
         * RB_ERR_FILE_NOT_FOUND when nothing matches, RB_ERR_PATH_NOT_FOUND when the directory does not exist.
         */
        int (*find_first)(void *ctx, const char *pattern, void **search, rbio_dirent *entry);
        /** The search's next entry, RB_ERR_FILE_NOT_FOUND after the last. */
        int (*find_next)(void *ctx, void *search, rbio_dirent *entry);
        void (*find_close)(void *ctx, void *search);

        /* The program's surroundings */

        /**
         * SHELL: runs a command, or the command interpreter itself when @p command is empty, with @p environment, the
         * program's as ENVIRON left it: NAME=value strings each ending with a zero byte, then an empty one.
         */
        int (*shell)(void *ctx, const char *command, const char *environment);

        /* Devices */

        /** SCRN: writes text to the screen as PRINT does. */
        int (*screen_write)(void *ctx, const uint8_t *data, size_t len);
        /** The screen's width in columns, for SCRN:, WIDTH and FILES. */
        int (*screen_width)(void *ctx);
        /** CONS: writes text to the console, through the system's standard output. */
        int (*console_write)(void *ctx, const uint8_t *data, size_t len);
        /** KYBD: waits for a key and gives its character. */
        int (*keyboard_read)(void *ctx, uint8_t *c);
        /** LPTn: (1 to 3): opens the printer port, writes to it, closes it. */
        int (*printer_open)(void *ctx, int port, void **handle);
        int (*printer_write)(void *ctx, void *handle, const uint8_t *data, size_t len);
        int (*printer_close)(void *ctx, void *handle);
        /**
         * COMn: (1 or 2): opens the serial port with its settings, waiting for its lines as they say:
         * RB_ERR_DEVICE_TIMEOUT when they do not come, RB_ERR_DEVICE_UNAVAILABLE when there is no such port.
         */
        int (*com_open)(void *ctx, int port, const rbio_com_options *options, void **handle);
        /** Reads what has come, up to @p len bytes, without waiting: @p got may be 0. */
        int (*com_read)(void *ctx, void *handle, uint8_t *buf, size_t len, size_t *got);
        int (*com_write)(void *ctx, void *handle, const uint8_t *data, size_t len);
        /** How many bytes wait in the receive buffer, and how many more it has room for: LOC and LOF. */
        int (*com_status)(void *ctx, void *handle, size_t *waiting, size_t *room);
        int (*com_close)(void *ctx, void *handle);
    } rbio_host;

#ifdef __cplusplus
}
#endif

#endif