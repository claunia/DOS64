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
 * @file controller.h
 * @brief The Bluetooth layer's controllers, as its files share them (D359): what each holds, and its commands.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_CONTROLLER_H
#define DOS64_DRIVERS_BLUETOOTH_CONTROLLER_H

#include "bluetooth.h"
#include "devices.h"
#include "hci.h"

#define CONTROLLERS     4
#define COMMAND_TIMEOUT 2000  ///< Milliseconds for a command's Command Complete or Command Status.

#define BT_ANSWER_MAX 64  ///< Return parameters kept of a Command Complete.

typedef enum
{
    SCAN_IDLE,
    SCAN_START,
    SCAN_INQUIRY,
    SCAN_LE,
    SCAN_NAMES,
} scan_phase;

typedef struct
{
    bool          used;
    volatile bool gone;
    uint32_t      id;
    uint32_t      generation;  ///< Changes as the slot's controller goes.
    bt_transport  transport;
    char          name[16];    ///< hci0...
    char          device[24];  ///< The transport's.
    uint8_t       state;       ///< DOS64_BLUETOOTH_*.
    bool          busy;        ///< A step or a system call sends commands.

    // The command waiting for its result.
    volatile uint16_t pending;
    volatile bool     answered;
    volatile uint8_t  answer_status;
    volatile uint8_t  answer_length;
    uint8_t           answer[BT_ANSWER_MAX];

    // What it is.
    uint8_t  address[6];
    uint8_t  hci_version, lmp_version;
    uint16_t hci_revision, lmp_subversion, manufacturer;
    uint8_t  features[8];
    bool     bredr, le;

    // The scan.
    scan_phase    phase;
    uint32_t      seconds;
    uint64_t      started;
    uint64_t      until;  ///< When the phase ends.
    volatile bool inquiry_complete;
    bool          name_waiting;
    volatile bool name_complete;
    uint8_t       name_address[6];
    uint32_t      inquiry_results, reports, names;

    bt_table table;
} controller;

extern controller bt_controllers[CONTROLLERS];

/**
 * Sends a command and waits for its result: the status it returned, 0 when it worked; -1 when it could not be sent or
 * the controller went away, -2 when no result came. Up to @p reply_size bytes of the return parameters after the
 * status go to @p reply. The caller has marked the controller busy.
 */
int bt_command(controller *c, uint16_t opcode, const void *parameters, uint8_t length, void *reply, size_t reply_size,
               uint32_t timeout);

/** As bt_command(), logging a failure as @p what's: true when it worked. */
bool bt_command_ok(controller *c, const char *what, uint16_t opcode, const void *parameters, uint8_t length,
                   void *reply, size_t reply_size);

#endif  // DOS64_DRIVERS_BLUETOOTH_CONTROLLER_H