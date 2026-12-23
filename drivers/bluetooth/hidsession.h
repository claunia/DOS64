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
 * @file hidsession.h
 * @brief A BR/EDR HID device's session (D376): when the host reads its SDP record, opens its two channels or waits for
 * the device to open them, and makes or takes away the kernel's devices, as a state machine without a transport.
 *
 * Written from the HID Profile 1.1.1, sections 4 and 7: the host reads the device's record once the link is encrypted
 * (a device answers SDP fully only then); a host that connected opens the control channel, then the interrupt one; a
 * device that reconnected opens them itself, and the host opens them only when it has not after a while. Reports are
 * taken once both are open and the record read. Either channel closing ends the session: the other is closed, the
 * keys and buttons go up, and the connection, which has nothing else, is let go. Each function returns what to do,
 * HIDS_DO_* bits, for the caller to carry out.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_HIDSESSION_H
#define DOS64_DRIVERS_BLUETOOTH_HIDSESSION_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define HIDS_WAIT_MS 3000  ///< How long a device that called is given to open its channels itself.

/// What the caller does.
#define HIDS_DO_QUERY          0x01  ///< Reads the HID record over SDP; then hids_queried().
#define HIDS_DO_OPEN_CONTROL   0x02  ///< Opens the control channel; then hids_opened() or hids_closed().
#define HIDS_DO_OPEN_INTERRUPT 0x04  ///< Opens the interrupt channel.
#define HIDS_DO_ATTACH         0x08  ///< Makes the kernel's devices, and takes reports from now on.
#define HIDS_DO_DETACH         0x10  ///< Takes the kernel's devices away, their keys and buttons up.
#define HIDS_DO_CLOSE          0x20  ///< Closes the channels still open, the interrupt one first.
#define HIDS_DO_DISCONNECT     0x40  ///< Lets the connection go.

/// A session's states.
#define HIDS_WAITING  0  ///< For the link's encryption.
#define HIDS_QUERYING 1  ///< SDP's answer.
#define HIDS_OPENING  2  ///< The channels.
#define HIDS_READY    3  ///< Reports go to the kernel's devices.
#define HIDS_DONE     4  ///< No HID device, or it went: the session holds nothing.

/// A channel's state.
#define HIDS_CLOSED 0
#define HIDS_ASKED  1  ///< The host is opening it.
#define HIDS_OPENED 2

    typedef struct
    {
        uint8_t  state;
        bool     incoming;  ///< The device called.
        uint8_t  control, interrupt;
        uint64_t wait_until;  ///< Until when a device that called is waited for to open its channels.
    } hid_session;

    /** A session for a connection, @p incoming when the device called. */
    void hids_init(hid_session *s, bool incoming);

    /** The link is encrypted: the record can be read. */
    uint32_t hids_encrypted(hid_session *s, uint64_t now);

    /** The record was read: @p hid when it is a HID device's, with its report descriptor. */
    uint32_t hids_queried(hid_session *s, bool hid, uint64_t now);

    /** A channel (@p interrupt, or the control one) opened, by either side. */
    uint32_t hids_opened(hid_session *s, bool interrupt, uint64_t now);

    /** A channel closed, by either side, or could not be opened. */
    uint32_t hids_closed(hid_session *s, bool interrupt);

    /** Time passes: a device that called and did not open its channels has them opened by the host. */
    uint32_t hids_tick(hid_session *s, uint64_t now);

    /** Whether reports go to the kernel's devices. */
    bool hids_ready(const hid_session *s);

    /** Whether the session keeps its connection: it is not done. */
    bool hids_holds(const hid_session *s);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_HIDSESSION_H