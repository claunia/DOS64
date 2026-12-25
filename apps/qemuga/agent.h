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
 * @file agent.h
 * @brief QEMUGA's protocol: QEMU's guest agent's requests read from a byte stream, carried out through the system's
 * calls, and answered (D401).
 *
 * What does not touch DOS64, so that the host's unit tests drive it with fakes: the requests are found in the stream
 * as qemu-ga finds them, a 0xFF byte throwing away what came before; each is parsed (json.c), its command looked up
 * and carried out through a qga_system the caller gives, and its answer, {"return": ...} or {"error": ...}, with the
 * request's "id", is written through it. Written from QEMU's guest agent protocol, as its QAPI schema documents it.
 * guest-exec's program runs once its answer has gone, and guest-shutdown, which has none, once it is read: the
 * requests after them wait meanwhile.
 */

#ifndef DOS64_APPS_QEMUGA_AGENT_H
#define DOS64_APPS_QEMUGA_AGENT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "json.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define QGA_REQUEST_MAX (128u << 10)  ///< A request's bytes at most.
#define QGA_REPLY_MAX   (128u << 10)  ///< An answer's.
#define QGA_VALUES      1024          ///< A request's JSON values at most.
#define QGA_READ_MAX    (48u << 10)   ///< guest-file-read's count at most.
#define QGA_OUTPUT_MAX  (32u << 10)   ///< What guest-exec keeps of a program's output and of its errors.
#define QGA_FILES       16            ///< Files open at once.
#define QGA_EXECS       4             ///< Programs whose status waits to be asked.
#define QGA_COMMAND_MAX 1024          ///< A program's command line.
#define QGA_ENVIRONMENT 4096          ///< The environment guest-exec gives it.

/// How guest-file-open opens a file, as the system's calls are told.
#define QGA_OPEN_READ     0x01
#define QGA_OPEN_WRITE    0x02
#define QGA_OPEN_CREATE   0x04
#define QGA_OPEN_TRUNCATE 0x08
#define QGA_OPEN_APPEND   0x10

/// guest-shutdown's modes.
#define QGA_POWER_OFF 0
#define QGA_REBOOT    1

    /** A drive, for guest-get-fsinfo. */
    typedef struct
    {
        char     filesystem[16];
        uint64_t total, free;  ///< Bytes.
    } qga_drive;

    /** A network interface, for guest-network-get-interfaces. */
    typedef struct
    {
        char     name[16];
        uint8_t  mac[6];
        uint32_t address, netmask;  ///< In network order's bytes, a.b.c.d as a << 24 | ...; 0 without one.
        uint64_t rx_bytes, rx_packets, rx_dropped, tx_bytes, tx_packets, tx_errors;
    } qga_interface;

    /** A program guest-exec runs. */
    typedef struct
    {
        const char    *command;      ///< What follows COMMAND.COM's /C.
        const char    *environment;  ///< Strings up to an empty one, or NULL for the agent's.
        const uint8_t *input;        ///< Its standard input, or NULL for none.
        size_t         input_length;
        bool           capture_out, capture_err, merge;  ///< merge: errors go with the output.
        uint8_t       *out, *err;                        ///< QGA_OUTPUT_MAX bytes each, for what is captured.
        size_t         out_length, err_length;
        bool           out_truncated, err_truncated;
        int            exit_code;
    } qga_exec;

    /** The system's calls the agent makes; each error is a negated DOS64_E_* code, as DOS64's calls give it. */
    typedef struct
    {
        void *context;

        /** Writes the agent's bytes to the host. */
        void (*send)(void *context, const void *data, size_t length);

        void (*version)(void *context, char *text, size_t size);    ///< DOS64's version, as "0.1.0".
        void (*host_name)(void *context, char *text, size_t size);  ///< The computer's name.
        int64_t (*utc)(void *context);                              ///< Microseconds since 1970.
        int64_t (*set_utc)(void *context, int64_t microseconds);
        void (*time_zone)(void *context, char *abbreviation, size_t size, int32_t *offset);  ///< Seconds east of UTC.
        void (*power)(void *context, int mode);  ///< QGA_POWER_OFF or QGA_REBOOT.

        int64_t (*open)(void *context, const char *path, unsigned flags);  ///< QGA_OPEN_*: a handle.
        int64_t (*read)(void *context, int64_t handle, void *buffer, size_t length);
        int64_t (*write)(void *context, int64_t handle, const void *buffer, size_t length);
        int64_t (*seek)(void *context, int64_t handle, int64_t offset, int whence);  ///< 0 set, 1 current, 2 end.
        int64_t (*flush)(void *context, int64_t handle);
        int64_t (*close)(void *context, int64_t handle);

        bool (*drive)(void *context, unsigned drive, qga_drive *info);          ///< 0 for A:; false when it has none.
        bool (*interface)(void *context, unsigned index, qga_interface *info);  ///< False past the last.

        /** Runs a program to its end: 0, or a negated DOS64_E_* code when it cannot be run. */
        int64_t (*exec)(void *context, qga_exec *exec);
    } qga_system;

    typedef struct
    {
        int64_t id;
        int64_t handle;
        bool    append;
    } qga_file;

    typedef struct
    {
        int64_t  pid;  ///< 0 for a free entry.
        bool     exited;
        qga_exec run;
        char     command[QGA_COMMAND_MAX];
        char     environment[QGA_ENVIRONMENT];
        bool     has_environment;
    } qga_program;

    typedef struct
    {
        const qga_system *system;

        // The request being read.
        char     request[QGA_REQUEST_MAX];
        size_t   length;
        unsigned depth;
        bool     in_string, escape, scalar, too_long;

        json_document document;
        json_value    values[QGA_VALUES];
        char          strings[QGA_REQUEST_MAX];
        char          reply[QGA_REPLY_MAX];
        uint8_t       data[QGA_REQUEST_MAX];  ///< File data and program input, decoded.

        qga_file     files[QGA_FILES];
        int64_t      next_file;
        qga_program  programs[QGA_EXECS];
        int64_t      next_pid;
        qga_program *waiting;  ///< The program guest-exec runs once it has answered.
        uint8_t      out[QGA_EXECS][QGA_OUTPUT_MAX], err[QGA_EXECS][QGA_OUTPUT_MAX];
        int          power;  ///< A guest-shutdown to carry out, or -1.

        // For QEMUGA /S.
        uint64_t requests, errors;
        char     last[48];
    } qga;

    void qga_init(qga *agent, const qga_system *system);

    /** Takes bytes from the host: each request they end is carried out and answered. */
    void qga_receive(qga *agent, const uint8_t *data, size_t length);

    /** Whether a request has begun and not ended. */
    bool qga_reading(const qga *agent);

    /** Closes the files guest-file-open left open, as the agent is unloaded. */
    void qga_close_all(qga *agent);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_APPS_QEMUGA_AGENT_H