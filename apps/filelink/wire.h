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
 * @file wire.h
 * @brief The commands FILELINK's frames carry, and their payloads as DR DOS 6's FILELINK lays them out.
 *
 * The payloads are DR DOS's structures byte for byte: numbers little-endian, strings ended by a NUL in fields of a
 * fixed size. DR DOS sends what its stack held after the NUL; DOS64 sends zeros there, and reads only up to the NUL
 * (D245).
 */

#ifndef FILELINK_WIRE_H
#define FILELINK_WIRE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// The commands. Requests go from the master to the slave; the sender of files is the master for TRANSMIT and the
/// slave for RECEIVE.
#define FL_QUIT          0x00  ///< Master: the slave ends.
#define FL_DATA          0x02  ///< Sender: the next part of a file, FL_DATA_MAX bytes but the last.
#define FL_END           0x03  ///< Sender: the end of a file, or of the list of files.
#define FL_DISK_FREE     0x05  ///< Slave, after a directory: u32 free bytes on its drive.
#define FL_PATH          0x06  ///< Sender or listing slave: the directory and the pattern (fl_path).
#define FL_FILE_PASSWORD 0x07  ///< Slave: asks for the password of the file named.
#define FL_REPLY         0x08  ///< Either: a u16 answer.
#define FL_RECEIVE       0x09  ///< Master: a request (fl_request) for the slave's files.
#define FL_DIRECTORY     0x0A  ///< Master: a request for a list of the slave's files.
#define FL_ENTRY         0x0B  ///< Sender or listing slave: a file (fl_entry).
#define FL_ERROR         0x0C  ///< Slave: a message for the master to show (fl_error).
#define FL_PASSWORD      0x0D  ///< Master: the password asked for, ";PASSWORD".
#define FL_TRANSMIT      0x0E  ///< Master: a request to take the master's files.
#define FL_QUESTION      0x0F  ///< Slave: a question for the master's user (fl_path).
#define FL_PATH_PASSWORD 0x10  ///< Slave: asks for the password of the directory named.
#define FL_HELLO         0x11  ///< DOS64's own: the master's version, which a DOS64 slave answers with its own (D246).

#define FL_REQUEST_SIZE 0x85
#define FL_PATH_SIZE    0x55
#define FL_ENTRY_SIZE   0x71
#define FL_ERROR_SIZE   0x59
#define FL_HELLO_SIZE   12

#define FL_VERSION 1  ///< DOS64's FILELINK: 1 does what DR DOS 6's does.

/// A request's switches.
#define FL_SWITCH_A 0x01  ///< Only files with the archive attribute.
#define FL_SWITCH_D 0x02  ///< Only files of the request's date or later.
#define FL_SWITCH_H 0x04  ///< Hidden and system files too.
#define FL_SWITCH_R 0x08  ///< Read-only files are overwritten.
#define FL_SWITCH_S 0x10  ///< The subdirectories' files too.
#define FL_SWITCH_U 0x20  ///< Only files the destination lacks or has older.
#define FL_SWITCH_P 0x40  ///< Each file is confirmed; a directory list pauses.
#define FL_SWITCH_M 0x80  ///< As /A, and the archive attribute of the files sent is turned off.

/// FL_QUESTION's kinds, and the answers.
#define FL_ASK_CONFIRM 1  ///< Transfer this file? FL_REPLY 0 for yes, 1 for no.
#define FL_ASK_KIND    2  ///< Is the destination named a file or a directory? FL_REPLY 0 for a file, 1 for a directory.

/// FL_ERROR's kinds.
#define FL_ERROR_FILE  0  ///< A message about a file, with DOS's error code.
#define FL_ERROR_FATAL 1  ///< An error that ends the request.

/// The messages FL_ERROR carries, DR DOS's numbers.
#define FL_MESSAGE_PATH         0x05  ///< The path is invalid or not found.
#define FL_MESSAGE_NAME         0x06  ///< The file name is invalid.
#define FL_MESSAGE_NOT_FOUND    0x0B  ///< No file matches.
#define FL_MESSAGE_MKDIR        0x65  ///< A directory could not be made.
#define FL_MESSAGE_DRIVE        0x68  ///< The drive is not ready, or its current directory cannot be read.
#define FL_MESSAGE_SYSTEM       0x69  ///< The file system refused, with the DOS error code.
#define FL_MESSAGE_SYSTEM_NOTE  0x6A  ///< The same, which does not end the request.
#define FL_MESSAGE_SHORT        0x71  ///< Not all of a file could be read.
#define FL_MESSAGE_DISK_FULL    0x7C  ///< A file could not be written.
#define FL_MESSAGE_NOT_ARCHIVED 0x7D  ///< /M: the destination's copy is not archived yet; skipped.
#define FL_MESSAGE_EXISTS       0x7E  ///< SLAVE /X: the file is there; skipped.
#define FL_MESSAGE_NEWER        0x81  ///< /U: the destination's copy is newer; skipped.
#define FL_FATAL_MEMORY         0x0D
#define FL_FATAL_DEVICE         0x67  ///< A device's name was given for a file.
#define FL_FATAL_PASSWORD       0x6B  ///< A wrong password, three times.
#define FL_FATAL_LINK           0x7B  ///< The link was lost, or a frame was not the one expected.

    /** FL_RECEIVE, FL_DIRECTORY and FL_TRANSMIT. */
    typedef struct
    {
        char     path[0x81];  ///< The source for RECEIVE and DIRECTORY, the destination for TRANSMIT; may be empty.
        uint16_t switches;    ///< FL_SWITCH_*.
        uint16_t date;        ///< /D's date, packed as DOS packs it.
    } fl_request;

    /** FL_PATH and FL_QUESTION. */
    typedef struct
    {
        uint16_t number;      ///< FL_PATH: the drive, 0 for A:; FL_QUESTION: FL_ASK_*.
        char     path[0x44];  ///< FL_PATH: the directory, "c:\dir"; FL_QUESTION: the file's directory.
        char     name[0x0F];  ///< FL_PATH: the pattern; FL_QUESTION: the file or the destination asked about.
    } fl_path;

    /** FL_ENTRY: a file as DOS's find gives it, and its directory. */
    typedef struct
    {
        uint8_t  attributes;
        uint16_t time, date;  ///< Packed as DOS packs them.
        uint32_t size;
        char     name[13];         ///< Its 8.3 name.
        char     directory[0x44];  ///< "c:\dir\sub", in lower case.
    } fl_entry;

    /** FL_ERROR. */
    typedef struct
    {
        uint16_t kind;        ///< FL_ERROR_*.
        int16_t  code;        ///< FL_ERROR_FILE: minus DOS's error code, or 0; FL_ERROR_FATAL: the error's number.
        uint16_t message;     ///< FL_ERROR_FILE: FL_MESSAGE_*.
        char     name[0x53];  ///< FL_ERROR_FILE: the file.
    } fl_error;

    /** FL_HELLO: "DOS64", its NUL, the version and the features both ends must have to use them. */
    typedef struct
    {
        uint16_t version;
        uint32_t features;
    } fl_hello;

    void fl_put_hello(const fl_hello *hello, uint8_t out[FL_HELLO_SIZE]);

    /** False when the payload is not DOS64's. */
    bool fl_get_hello(const uint8_t *data, size_t length, fl_hello *hello);

    void fl_put_request(const fl_request *request, uint8_t out[FL_REQUEST_SIZE]);
    void fl_get_request(const uint8_t *data, size_t length, fl_request *request);
    void fl_put_path(const fl_path *path, uint8_t out[FL_PATH_SIZE]);
    void fl_get_path(const uint8_t *data, size_t length, fl_path *path);
    void fl_put_entry(const fl_entry *entry, uint8_t out[FL_ENTRY_SIZE]);
    void fl_get_entry(const uint8_t *data, size_t length, fl_entry *entry);
    void fl_put_error(const fl_error *error, uint8_t out[FL_ERROR_SIZE]);
    void fl_get_error(const uint8_t *data, size_t length, fl_error *error);

    /** A little-endian number of a payload; 0 past its end. */
    uint32_t fl_get_number(const uint8_t *data, size_t length, size_t at, size_t bytes);

    /** Copies a NUL-ended string from a payload's field, cut to fit @p size bytes with its NUL. */
    void fl_get_string(const uint8_t *data, size_t length, size_t at, size_t field, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif