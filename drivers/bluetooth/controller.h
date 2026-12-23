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
#include "l2cap.h"

#define CONTROLLERS     4
#define COMMAND_TIMEOUT 2000  ///< Milliseconds for a command's Command Complete or Command Status.

#define BT_ANSWER_MAX 64  ///< Return parameters kept of a Command Complete.

#define BT_RX_SLOTS      8   ///< ACL packets and connections' events waiting for deferred work.
#define BT_TX_SLOTS      16  ///< PDUs waiting to go.
#define BT_QUEUED_MAX    8   ///< Commands queued by what must not wait.
#define BT_QUEUED_PARAMS 64  ///< LE Set CIG Parameters of two CISes takes 33.

/** A packet the interrupt handed over, for connection.c's deferred work. */
typedef struct
{
    uint8_t  type;  ///< HCI_EVENT_PACKET or HCI_ACL_PACKET.
    uint16_t length;
    uint8_t  data[HCI_ACL_MAX];
} bt_rx_slot;

/** A PDU to go, cut into ACL packets as it goes. */
typedef struct
{
    uint32_t link;  ///< 0 once its connection went: dropped.
    uint16_t handle;
    bool     le;
    uint16_t length, sent;
    uint8_t  pdu[L2CAP_PDU_MAX];
} bt_tx_slot;

struct controller;

/**
 * A queued command's result, from deferred work, the controller held: @p status as bt_command() returns it, and its
 * return parameters after the status.
 */
typedef void (*bt_command_done)(struct controller *c, uint16_t opcode, const uint8_t *parameters, uint8_t length,
                                int status, const uint8_t *reply, size_t reply_length, uint64_t cookie);

/** A command queued, sent by deferred work when the controller is free. */
typedef struct
{
    uint16_t        opcode;
    uint8_t         length;
    uint32_t        link;  ///< The connection it is for, told when it fails; 0 for none.
    bt_command_done done;  ///< Told its result, or NULL (D386).
    uint64_t        cookie;
    uint8_t         parameters[BT_QUEUED_PARAMS];
} bt_queued_command;

typedef enum
{
    SCAN_IDLE,
    SCAN_START,
    SCAN_INQUIRY,
    SCAN_LE,
    SCAN_NAMES,
} scan_phase;

typedef struct controller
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
    bool          restart;     ///< To start again once it is not busy.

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

    // Connections (connection.c).
    uint8_t           commands[64];          ///< Read Local Supported Commands', all 0 when it failed.
    uint16_t          acl_mtu, acl_packets;  ///< The controller's ACL buffers: 0 packets, no connections.
    uint16_t          le_mtu, le_packets;    ///< LE's own, 0 when it shares BR/EDR's.
    uint8_t           sco_mtu;               ///< The longest SCO packet's data, as Read Buffer Size tells (D383).
    uint16_t          sco_packets;
    volatile uint16_t acl_free, le_free;  ///< Buffers not holding a packet sent.
    uint32_t          connecting;         ///< The connection being made, which is one at a time.
    volatile bool     rx_queued, tx_queued, queued_queued;
    bool              tx_running;
    volatile uint32_t rx_head, rx_tail;
    uint32_t          rx_dropped;
    uint32_t          tx_head, tx_tail, tx_dropped;
    uint32_t          queued_head, queued_tail;
    bt_rx_slot        rx[BT_RX_SLOTS];
    bt_tx_slot        tx[BT_TX_SLOTS];
    bt_queued_command queued[BT_QUEUED_MAX];

    // Paired devices coming back (listen.c).
    uint8_t       scan_enable;       ///< Write Scan Enable's value set, 0 after a reset.
    bool          background;        ///< LE's passive scan for paired devices runs.
    uint64_t      background_since;  ///< When it started.
    volatile bool name_queued;       ///< A remote name of a connected device waits for deferred work.
    uint8_t       named_address[6];
    char          named[BT_NAME_MAX + 1];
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

/** The controller of index @p index, as programs number them: NULL past the last. */
controller *bt_controller_at(uint64_t index);

/** The index of @p c, as programs number it; -1 when it is gone. */
int bt_controller_index(const controller *c);

/** Marks the controller free again, sending what was queued meanwhile. */
void bt_release(controller *c);

/** Reads what connections need: the buffers, the commands, and sets the page timeout. As the controller starts. */
void bt_connections_start(controller *c);

/** Drops every connection of the controller, as it is reset, turned off or unplugged: from deferred work. */
void bt_connections_reset(controller *c);

/** Drops the connections of controllers gone, from deferred work after bt_controller_remove(). */
void bt_connections_gone(void *unused);

/**
 * Takes a packet of connections from the interrupt: true when it was one (ACL data, a connection's events, completed
 * packets), which it handles or queues for deferred work.
 */
bool bt_connections_receive(controller *c, uint8_t type, const uint8_t *packet, size_t length);

/** Sends the queued commands, from deferred work, when the controller is not busy. */
void bt_send_queued(void *controller);

/**
 * Queues a command, sent by deferred work once the controller is free, for what must not wait: false when the queue is
 * full. A failure is told to the connection @p link's owner when it is one that makes or ends it.
 */
bool bt_queue_command(controller *c, uint16_t opcode, const void *parameters, uint8_t length, uint32_t link);

/** Queues a command as bt_queue_command() does, whose result goes to @p done with @p cookie (D386). */
bool bt_queue_command_done(controller *c, uint16_t opcode, const void *parameters, uint8_t length, bt_command_done done,
                           uint64_t cookie);

/** Has the connections' sending work run, for data queued by another than L2CAP: the isochronous channels'. */
void bt_tx_kick(controller *c);

/** The connections made of controller @p index: their numbers, at most @p max, and their count. */
int bt_links(int index, uint32_t *ids, int max);

/** The connection made of @p handle: its number, or 0. */
uint32_t bt_link_by_handle(const controller *c, uint16_t handle);

/** The connection, made or being made, to @p address over BR/EDR or LE: its number, or 0. */
uint32_t bt_link_by_address(const controller *c, const uint8_t address[6], bool le);

/** Sets up listening for paired devices as the controller starts (listen.c): from deferred work, the controller held.
 */
void bt_listen_start(controller *c);

/** Stops LE's background scan before the controller scans for a program: the controller held. */
void bt_listen_pause(controller *c);

/** A connection made: a paired device without a name is asked for it (listen.c). From deferred work. */
void bt_listen_link_up(uint32_t link);

/** Deferred work: the remote name the interrupt kept in @p controller given to the device's bond. */
void bt_listen_named(void *controller);

/** Registers listen.c's owner of the connections devices make to DOS64, and its timer. */
void bt_listen_init(void);

/** Asks a BR/EDR device for its name, which bt_listen_named() gives its bond when it comes. From deferred work. */
void bt_listen_ask_name(controller *c, const uint8_t address[6]);

/** Starts DOS64's SDP server, which answers the channels devices open to PSM 1 (sdpserver.c). */
void bt_sdp_server_init(void);

/** Takes the RFCOMM sessions devices open on L2CAP's PSM 3 (rfcommlink.c, D383). */
void bt_rfcomm_init(void);

#ifdef DOS64_BLUETOOTH_SELFTEST
/** A test build's self test (selftest.c), started as a controller is on. */
void bt_selftest_start(void);
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_CONTROLLER_H