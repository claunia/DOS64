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
 * @file bluetooth.h
 * @brief The kernel's Bluetooth layer, as its transports, the kernel's start-up and its profiles see it (D358, D359,
 * D370).
 *
 * The profiles (SDP, HID, ATT and GATT, SMP, the audio profiles) reach their devices through connections and L2CAP's
 * channels:
 *
 * - **Connections**: bt_connect() calls a device, BR/EDR or LE, and returns at once; its bt_link_ops.connected tells
 *   how it went, and bt_link_ops.disconnected when it goes, whoever ended it. A connection is known by its link
 *   number, which no other connection takes again. bt_link_listen() decides which devices that call DOS64 are
 *   answered (none until it is called).
 * - **Channels**: bt_l2cap_open() opens a channel to a PSM over a connection, a basic mode channel on BR/EDR and a
 *   credit-based one (to an SPSM) on LE; bt_channel_ops.opened tells it is open, bt_channel_ops.closed that it closed
 *   or could not open. bt_l2cap_listen() takes the channels devices open to a PSM. bt_l2cap_fixed() takes LE's fixed
 *   channels, ATT's (CID 4) and SMP's (CID 6), on every LE connection: opened as the connection is made, closed as it
 *   goes. A channel is known by its connection's link number and its CID on DOS64's side, which for a fixed channel
 *   is the fixed CID.
 * - **Data**: bt_l2cap_send() sends an SDU, which the layer cuts into ACL packets as the controller's buffers allow,
 *   and bt_channel_ops.received hands each SDU that comes, whole. On LE's credit-based channels an SDU waits for the
 *   peer's credits, and bt_channel_ops.sent tells when the next one may be sent.
 * - **Context**: every callback runs from deferred work, never from an interrupt, one at a time; it must not wait.
 *   The functions here never wait either, so a callback may call them: what they send is queued. They are called
 *   from deferred work or system calls, never from an interrupt.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_BLUETOOTH_H
#define DOS64_DRIVERS_BLUETOOTH_BLUETOOTH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** A controller's transport: what it is, and how a packet goes to it. */
typedef struct
{
    const char *name;  ///< The device's, as the log names it: "xhci0:3". Copied.
    uint16_t    vendor, product;
    void       *context;

    /**
     * Sends a packet, HCI_COMMAND_PACKET or HCI_ACL_PACKET, without its type's byte, waiting until it is sent: 0, or
     * -1 when it could not be. Called from system calls and deferred work, never from an interrupt.
     */
    int (*send)(void *context, uint8_t type, const uint8_t *packet, size_t length);

    /**
     * Takes what comes on the bulk IN endpoint as events while @p events, as a vendor's bootloader sends them, and as
     * ACL data again after (D377). NULL when the transport cannot.
     */
    void (*bulk_events)(void *context, bool events);

    /**
     * Carries SCO data for @p links synchronous links, their air coding transparent or CVSD from 16-bit samples, or
     * none (D383): USB's isochronous interface in the alternate setting for them, its streams started, or stopped in
     * alternate setting 0. The bytes each packet of the stream carries, which bt_sco_transmit() fills going out; 0 for
     * none; -1 when it cannot. From deferred work. NULL when the transport has no synchronous data.
     */
    int (*sco)(void *context, int links, bool transparent);
} bt_transport;

/// bt_transport.send()'s type for a command on the bulk OUT endpoint, as a vendor's setup sends some (D377).
#define BT_TRANSPORT_BULK_COMMAND 0x81

/**
 * Fills @p out with the next @p room bytes of SCO packets for the controller in slot @p slot, as its transport's
 * isochronous stream takes them: their count, 0 when no synchronous link is up (D383). From the transport's interrupt.
 */
size_t bt_sco_transmit(int slot, uint8_t *out, size_t room);

/** Adds a controller, which the layer then starts from deferred work: its slot, or -1 when there is no room. */
int bt_controller_add(const bt_transport *transport);

/** Takes a controller away, as it is unplugged: the layer calls its transport no more once this returns. */
void bt_controller_remove(int slot);

/**
 * Hands the layer a whole packet the controller sent, HCI_EVENT_PACKET or HCI_ACL_PACKET, without its type's byte. From
 * the transport's interrupt: the layer copies what it keeps.
 */
void bt_receive(int slot, uint8_t type, const uint8_t *packet, size_t length);

// ----- Connections and channels, for the profiles

/** What a connection tells its owner. */
typedef struct
{
    /**
     * A device calls DOS64 (BR/EDR): true to answer it. Only bt_link_listen()'s is asked; NULL answers none.
     * @p address is as HCI sends it, its least significant byte first.
     */
    bool (*accept)(void *context, int controller, const uint8_t address[6], uint32_t device_class);

    /** The connection is made, @p status 0, or failed: an HCI error code, or -1 when the controller gave none. */
    void (*connected)(void *context, uint32_t link, int status);

    /** The connection went, for @p reason (an HCI error code: 13h the peer ended it, 16h DOS64 did). */
    void (*disconnected)(void *context, uint32_t link, uint8_t reason);

    /** BR/EDR: an Echo Response came, @p status 0, or the peer rejected the request (-1). May be NULL. */
    void (*echo)(void *context, uint32_t link, int status, const uint8_t *data, size_t length);
} bt_link_ops;

/** What a channel tells its owner. */
typedef struct
{
    void (*opened)(void *context, uint32_t link, uint16_t cid);

    /**
     * The channel closed, or could not open: @p reason 0 when it closed, an L2CAP connection result when the peer
     * refused it, or a negative L2CAP_CLOSED_* (l2cap.h).
     */
    void (*closed)(void *context, uint32_t link, uint16_t cid, int reason);

    /** An SDU came, whole; @p data is valid only during the call. */
    void (*received)(void *context, uint32_t link, uint16_t cid, const uint8_t *data, size_t length);

    /** LE's credit-based channels: the SDU that waited for credits has gone. May be NULL. */
    void (*sent)(void *context, uint32_t link, uint16_t cid);
} bt_channel_ops;

/** A connection, as bt_link_info() describes it. */
typedef struct
{
    int      controller;  ///< Its index, as the system calls number them.
    bool     le;
    bool     central;  ///< DOS64's role.
    bool     incoming;
    uint8_t  address_type;  ///< BT_ADDRESS_* (hci.h).
    uint8_t  address[6];    ///< As HCI sends it.
    uint16_t handle;
    uint16_t interval, latency, timeout;  ///< LE's parameters, in HCI's units.
    uint32_t features;                    ///< BR/EDR: the peer's L2CAP extended features, once known.
} bt_link_info;

/**
 * Calls a device from controller @p controller (an index, as the system calls number them): BR/EDR when
 * @p address_type is BT_ADDRESS_BREDR, otherwise LE to a public or random address. @p address is as HCI sends it.
 * Returns 0 with the connection's number in @p link, then tells @p ops->connected; or -DOS64_E_*: no such controller,
 * not on, another connection being made, already connected, no room.
 */
int bt_connect(int controller, const uint8_t address[6], uint8_t address_type, const bt_link_ops *ops, void *context,
               uint32_t *link);

/** Ends a connection, or gives up making it, for @p reason (13h, the user's): 0 or -DOS64_E_*. */
int bt_disconnect(uint32_t link, uint8_t reason);

/** Describes a connection made: false when there is none of that number. */
bool bt_link_info_get(uint32_t link, bt_link_info *info);

/** BR/EDR: sends an L2CAP Echo Request with up to 40 bytes of @p data; the connection's echo tells its answer. */
int bt_link_echo(uint32_t link, const uint8_t *data, size_t length);

/** Sets who answers the devices that call DOS64, and owns the connections they make. */
void bt_link_listen(const bt_link_ops *ops, void *context);

/** Opens a channel to @p psm over a connection made: 0 with its CID in @p cid, then @p ops->opened or ->closed. */
int bt_l2cap_open(uint32_t link, uint16_t psm, const bt_channel_ops *ops, void *context, uint16_t *cid);

/** Takes the channels devices open to @p psm, on BR/EDR or (@p le) LE: 0, or -DOS64_E_* when the table is full. */
int bt_l2cap_listen(uint16_t psm, bool le, const bt_channel_ops *ops, void *context);

/** Takes LE's fixed channel @p cid (ATT's, 4, or SMP's, 6) on every LE connection: 0, or -DOS64_E_*. */
int bt_l2cap_fixed(uint16_t cid, const bt_channel_ops *ops, void *context);

/**
 * Sends an SDU on a channel open, or a PDU on an LE fixed channel: 0, or -DOS64_E_*: no such channel (not found), too
 * long (invalid data), or busy, when the queue is full or an LE SDU still waits for credits (bt_channel_ops.sent tells
 * when to try again).
 */
int bt_l2cap_send(uint32_t link, uint16_t cid, const void *data, size_t length);

/** Closes a channel; bt_channel_ops.closed tells when it is closed. */
int bt_l2cap_close(uint32_t link, uint16_t cid);

/** A channel's PSM, and the longest SDU the peer takes (at most L2CAP_MTU): false when there is no such channel. */
bool bt_l2cap_channel_info(uint32_t link, uint16_t cid, uint16_t *psm, uint16_t *mtu);

// ----- RFCOMM, and the SDP server's records (D383)

/** What an RFCOMM data link connection (DLC) tells its owner, from deferred work as the channels' callbacks. */
typedef struct
{
    /** The DLC is open, to or from server channel @p channel; @p mtu is the longest data bt_rfcomm_send() takes. */
    void (*opened)(void *context, uint32_t dlc, uint32_t link, uint8_t channel, uint16_t mtu);

    /** The DLC closed, or could not open: @p reason 0, or a negative RFCOMM_CLOSED_* (rfcomm.h). */
    void (*closed)(void *context, uint32_t dlc, int reason);

    /** Data came; @p data is valid only during the call. */
    void (*received)(void *context, uint32_t dlc, const uint8_t *data, size_t length);

    /** The peer's modem status changed: its V.24 signals, RFCOMM_MODEM_* (rfcomm.h). May be NULL. */
    void (*modem)(void *context, uint32_t dlc, uint8_t signals);

    /** A send refused as busy may be tried again. May be NULL. */
    void (*sent)(void *context, uint32_t dlc);
} bt_rfcomm_ops;

/**
 * Opens a DLC to the device's RFCOMM server channel @p channel (1 to 30, as its SDP record says) over a BR/EDR
 * connection: RFCOMM's session on L2CAP's PSM 3 is opened first when the connection has none. 0 with the DLC's number,
 * never used again, in @p dlc, then @p ops->opened or ->closed; or -DOS64_E_*.
 */
int bt_rfcomm_open(uint32_t link, uint8_t channel, const bt_rfcomm_ops *ops, void *context, uint32_t *dlc);

/**
 * Takes the DLCs devices open to DOS64's server channel @p channel, or to the first one free when it is 0: the channel
 * taken (1 to 30, for the service's SDP record), or -DOS64_E_*: DOS64_E_ALREADY_ASSIGNED when it is taken.
 */
int bt_rfcomm_listen(uint8_t channel, const bt_rfcomm_ops *ops, void *context);

/** Stops taking DLCs on a server channel; those open stay. */
void bt_rfcomm_unlisten(uint8_t channel);

/** The context a server channel is listened on with: NULL when nobody listens on it. */
void *bt_rfcomm_listener(uint8_t channel);

/**
 * Sends data on an open DLC, at most its MTU: 0, or -DOS64_E_*: DOS64_E_WOULD_BLOCK without credits or room in the
 * controller's queue (bt_rfcomm_ops.sent tells when to try again), DOS64_E_INVALID_DATA past the MTU,
 * DOS64_E_NOT_CONNECTED when it is not open.
 */
int bt_rfcomm_send(uint32_t dlc, const void *data, size_t length);

/** Sets DOS64's modem status on a DLC (RFCOMM_MODEM_*), sent with MSC: 0, or -DOS64_E_NOT_CONNECTED. */
int bt_rfcomm_modem(uint32_t dlc, uint8_t signals);

/** Closes a DLC: bt_rfcomm_ops.closed tells when it is. 0, or -DOS64_E_NOT_CONNECTED. */
int bt_rfcomm_close(uint32_t dlc);

/** A DLC's connection, server channel and MTU: false when there is no such DLC open. */
bool bt_rfcomm_info(uint32_t dlc, uint32_t *link, uint8_t *channel, uint16_t *mtu);

/**
 * Adds a service record to DOS64's SDP server, which devices see when they look at DOS64's services: a data element
 * sequence of attributes whose first is the record's handle (attribute 0, a 32-bit integer), which the server writes.
 * 0 with the handle in @p handle, or -DOS64_E_*: DOS64_E_INVALID_DATA for a record malformed or longer than 512 bytes,
 * DOS64_E_NO_MEMORY when 16 are there already. The record is copied.
 */
int bt_sdp_add(const uint8_t *record, size_t length, uint32_t *handle);

/** Takes a record added back: 0, or -DOS64_E_INVALID_HANDLE. */
int bt_sdp_remove(uint32_t handle);

// ----- SCO and eSCO links (D383)

/** What a synchronous link tells its owner. */
typedef struct
{
    /** The link is up, @p status 0, or could not be made: an HCI error code, or -1. From deferred work. */
    void (*connected)(void *context, uint32_t sco, int status);

    /** The link went, for @p reason, an HCI error code. From deferred work. */
    void (*disconnected)(void *context, uint32_t sco, uint8_t reason);

    /**
     * The next @p length bytes to send: 16-bit samples at 8 kHz, mono, least significant byte first, for a CVSD link;
     * the transparent stream's bytes for a transparent one. From the transport's interrupt, with interrupts off: it
     * must be quick and never wait. Bytes it leaves as they are go as zeros.
     */
    void (*fill)(void *context, uint32_t sco, uint8_t *data, size_t length);

    /** Bytes received, as fill() gives them; zeros where the controller received none. From the interrupt too. */
    void (*received)(void *context, uint32_t sco, const uint8_t *data, size_t length);
} bt_sco_ops;

/**
 * Sets a synchronous link up on a BR/EDR connection, its air coding CVSD from the host's 16-bit samples, or transparent
 * (mSBC's bytes) with @p transparent: eSCO with the Hands-Free profile's settings tried first, best first (S3, S2, S1
 * for CVSD, T2, T1 for transparent), then SCO's (D1, D0) for CVSD. One link a controller at a time. 0 with the link's
 * number in @p sco, then @p ops->connected; or -DOS64_E_*: DOS64_E_NOT_CONNECTED, DOS64_E_ALREADY_ASSIGNED when the
 * controller has a synchronous link, DOS64_E_NOT_SUPPORTED when its transport carries none.
 */
int bt_sco_open(uint32_t link, bool transparent, const bt_sco_ops *ops, void *context, uint32_t *sco);

/**
 * Takes the synchronous link the device of a connection sets up itself, with @p ops (NULL stops taking it): its
 * coding as with bt_sco_open(). @p ops->connected tells of it with its number. 0, or -DOS64_E_*.
 */
int bt_sco_accept(uint32_t link, bool transparent, const bt_sco_ops *ops, void *context);

/** Ends a synchronous link, or gives up setting it up: its disconnected tells when it is gone. 0, or -DOS64_E_*. */
int bt_sco_close(uint32_t sco);

/** A synchronous link up: its connection, whether it is eSCO, its air mode (HCI_AIR_*). False when there is none. */
bool bt_sco_info(uint32_t sco, uint32_t *link, bool *esco, uint8_t *air_mode);

/** Registers the Bluetooth system calls. */
void bluetooth_syscalls_init(void);

#endif  // DOS64_DRIVERS_BLUETOOTH_BLUETOOTH_H