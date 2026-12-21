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
 * @file lockdown.h
 * @brief lockdown: the iPhone's service on port 62078 that tells about it, pairs it and opens sessions with it.
 *
 * Each message, in both directions, is its length in 4 bytes, big-endian, then an XML property list. A request is a
 * dictionary with Request, the request's name, Label, the host's, and the request's own keys; its answer has the same
 * Request, and either Result, Success, or Error, a name for what went wrong, as PairingDialogResponsePending while the
 * iPhone asks whether to trust the computer. One request is answered before the next is sent. The facts are from
 * libimobiledevice, LGPL-2.1-or-later, whose code is not used.
 *
 * As usbmux.c, this file knows nothing of where the bytes go: its user gives it what the connection brings, which may
 * split or join messages, and a function that sends, raw at first and through TLS once a session asks for it.
 */

#ifndef DOS64_LOCKDOWN_H
#define DOS64_LOCKDOWN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "plist.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define LOCKDOWN_PORT 62078

/// The longest message the host takes, and the longest it sends.
#define LOCKDOWN_IN_MAX  65536u
#define LOCKDOWN_OUT_MAX 16384u

    typedef struct lockdown lockdown;

    /** What the user gives lockdown. */
    typedef struct
    {
        void *context;

        /** Sends all of @p length bytes, or queues them to be sent: false when it cannot. */
        bool (*send)(void *context, const uint8_t *data, uint32_t length);

        /**
         * The answer to the request @p request: @p error is NULL when it succeeded, else the iPhone's Error, or
         * "Failure" for a Result of Failure, or "BadReply" for an answer to another request or none that reads. @p
         * reply is the answer, valid until this returns, or NULL when it did not read.
         */
        void (*answered)(void *context, const char *request, const plist_node *reply, const char *error);
    } lockdown_host;

    /** Writes a request's own keys, after Label and Request. */
    typedef void (*lockdown_fields)(plist_writer *w, void *context);

    struct lockdown
    {
        lockdown_host host;
        char          label[32];
        char          pending[32];  ///< The request waiting for its answer, or "".
        uint32_t      have;         ///< Bytes of the answer gathered in in.
        uint8_t       in[4 + LOCKDOWN_IN_MAX];
        char          out[LOCKDOWN_OUT_MAX];
        uint8_t       arena[2 * LOCKDOWN_IN_MAX];  ///< The answer's nodes.
    };

    /** Sets @p l up, its requests labelled with @p label. */
    void lockdown_init(lockdown *l, const lockdown_host *host, const char *label);

    /**
     * Sends request @p name, with the keys @p fields writes, when no other is waiting: false when one is, or when it
     * could not be written or sent.
     */
    bool lockdown_request(lockdown *l, const char *name, lockdown_fields fields, void *context);

    /** QueryType: the answer's Type is com.apple.mobile.lockdown for an iPhone that is not being restored. */
    bool lockdown_query_type(lockdown *l);

    /** GetValue: @p key, or every value when NULL, of @p domain, or of no domain when NULL; the answer's Value. */
    bool lockdown_get_value(lockdown *l, const char *domain, const char *key);

    /** Takes what the connection brought. */
    void lockdown_input(lockdown *l, const uint8_t *data, uint32_t length);

    /** Forgets the request waiting and what was gathered, as when the connection ends. */
    void lockdown_reset(lockdown *l);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_LOCKDOWN_H