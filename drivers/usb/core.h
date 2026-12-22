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
 * @file core.h
 * @brief The USB core: devices on the bus, transfers, and the class drivers' entry points.
 */

#ifndef DOS64_DRIVERS_USB_CORE_H
#define DOS64_DRIVERS_USB_CORE_H

#include <stdbool.h>
#include <stdint.h>

#include <dos64/syscalls.h>
#include <usb/usb.h>

/// Speeds, as xHCI's port speed IDs give them; the other controllers' drivers use the same numbers.
#define USB_SPEED_FULL  1
#define USB_SPEED_LOW   2
#define USB_SPEED_HIGH  3
#define USB_SPEED_SUPER 4  ///< SuperSpeed; xHCI's higher IDs (5 SuperSpeedPlus Gen 2, 6 and 7 with two lanes) are too.

/** SuperSpeed or faster: endpoint 0 has 512-byte packets and bMaxPacketSize0 is an exponent. */
static inline bool usb_speed_super(uint8_t speed) { return speed >= USB_SPEED_SUPER; }

#define USB_MAX_CHILDREN 15

typedef struct usb_device usb_device;
typedef struct usb_host   usb_host;

/** One bulk transfer of a group that usb_transfers() queues together. */
typedef struct
{
    uint8_t  endpoint;
    uint16_t stream;  ///< Its stream, on an endpoint configured with streams; 0 on one without.
    void    *data;
    uint32_t length;
    /// Set by usb_transfers(): the bytes moved, -1 on an error or when it was cancelled, -2 on a timeout.
    int      moved;
} usb_bulk;

/** Called, in interrupt context, with each report an interrupt IN endpoint gives. */
typedef void (*usb_report_callback)(void *context, const uint8_t *data, uint32_t length);

/// Isochronous streams (D347): the packets of an endpoint queued ahead, one each service interval, each one's length
/// and status given back as it ends and the packet then queued again.

#define USB_ISO_PACKETS_MAX 128  ///< The packets a stream has queued at most.

/// What became of a packet of an isochronous stream.
#define USB_ISO_OK    0
#define USB_ISO_ERROR (-1)  ///< Lost: a CRC or bit stuffing error, an overrun or an underrun, a (micro)frame missed.
#define USB_ISO_FRESH 1     ///< Not transferred yet: the stream starts, and the packet is to be filled.

/** A packet of an isochronous stream: what one service interval of its endpoint moves. */
typedef struct
{
    uint8_t *data;    ///< Its buffer, the stream's packet size long: the controller's, until the callback returns.
    uint32_t length;  ///< IN: the bytes received. OUT: the bytes to send, set by the callback.
    int      status;  ///< USB_ISO_*.
} usb_iso_packet;

/**
 * Called for each packet of a stream, in the order they were queued, as the controller ends it, in its interrupt or on
 * the timer tick with interrupts off; and for each one with USB_ISO_FRESH as the stream starts. An IN packet holds what
 * came; an OUT packet is filled with what goes next, and its length set; then the packet is queued again, after
 * every other one queued.
 */
typedef void (*usb_iso_callback)(void *context, usb_iso_packet *packet);

/** An isochronous stream, as usb_iso_start() starts it on an endpoint usb_configure_endpoint() made usable. */
typedef struct
{
    uint8_t          endpoint;     ///< Its address: number, and 0x80 for IN.
    uint16_t         packets;      ///< Packets queued ahead, at most USB_ISO_PACKETS_MAX.
    uint32_t         packet_size;  ///< The most a packet moves: at most the endpoint's packets of a service interval.
    usb_iso_callback callback;
    void            *context;
} usb_iso_stream;

/**
 * What a host controller driver (xHCI, EHCI, OHCI) does for the USB core and the class drivers. Each controller
 * registers one usb_host; root ports, hot-plugging on them and the controller's own interrupts stay in its driver.
 */
typedef struct
{
    /**
     * Takes a device a port has just reset (speed, route, parent and TT filled in): what the controller keeps for it,
     * and its address (xHCI's Address Device, or SET_ADDRESS); endpoint 0 is usable after it.
     */
    bool (*add_device)(usb_device *device);

    /** Forgets a device that went away, and frees what the controller kept for it. */
    void (*remove_device)(usb_device *device);

    /** Endpoint 0's real maximum packet size, once the device descriptor says it. */
    bool (*set_max_packet0)(usb_device *device, uint16_t max_packet);

    /** The device is a hub: its port count, TT think time and multi-TT, as far as the controller needs them. */
    bool (*set_hub)(usb_device *device);

    int (*control)(usb_device *device, const usb_setup *setup, void *data, uint32_t timeout);
    bool (*configure_endpoint)(usb_device *device, const usb_endpoint *endpoint);
    int (*transfer)(usb_device *device, uint8_t endpoint, void *data, uint32_t length, uint32_t timeout);
    bool (*clear_halt)(usb_device *device, uint8_t endpoint);
    bool (*listen)(usb_device *device, uint8_t endpoint, uint16_t length, usb_report_callback callback, void *context);

    /** Stops listening to an endpoint, which is free for transfers or another listen after it. */
    void (*unlisten)(usb_device *device, uint8_t endpoint);

    /** The streams a bulk endpoint was configured with, stream IDs 1 to that many; 0 for none. NULL: none ever. */
    uint16_t (*streams)(usb_device *device, uint8_t endpoint);

    /** Bulk transfers on different endpoints, queued together (usb_transfers). NULL when the controller has none. */
    int (*transfers)(usb_device *device, usb_bulk *list, unsigned count, uint32_t timeout);

    /**
     * Starts an isochronous stream on an endpoint configured for it (usb_iso_start), or starts it again: packets that
     * are still queued from before it stopped stay queued. Never waits: interrupts may be off. NULL when the controller
     * has no isochronous transfers.
     */
    bool (*iso_start)(usb_device *device, const usb_iso_stream *stream);

    /**
     * Stops an endpoint's stream: the callback is not called again, and packets still queued end by themselves. Never
     * waits. The endpoint's memory goes when it is configured again or the device goes.
     */
    void (*iso_stop)(usb_device *device, uint8_t endpoint);
} usb_host_ops;

/** Times a port's device may fail to enumerate in a row before the port is tried only now and then. */
#define USB_ENUMERATE_ATTEMPTS 3

/** Milliseconds between the tries of a port whose device failed USB_ENUMERATE_ATTEMPTS times. */
#define USB_RETRY_INTERVAL 30000

/**
 * A port's failed enumerations. A device that does not work is tried only now and then: each reset of its port is a
 * change again, and it may also drop off and come back, so neither changes nor disconnections set the count back; a
 * device that works does.
 */
typedef struct
{
    uint8_t  failures;
    uint64_t retry_at;  ///< Tick of the next try once failures reached USB_ENUMERATE_ATTEMPTS.
} usb_port_retry;

/** A host controller, as the core sees it. */
struct usb_host
{
    const usb_host_ops *ops;
    void               *data;     ///< The controller driver's own.
    char                name[8];  ///< "xhci0", "ehci1".
};

/** What a class driver keeps for an interface it took. */
typedef struct usb_driver_instance
{
    void (*detach)(struct usb_driver_instance *instance);  ///< The device went away; free what it held.
} usb_driver_instance;

/** A device on the bus: where it hangs, and what it is. */
struct usb_device
{
    usb_host   *host;
    void       *host_data;    ///< What the controller keeps for the device.
    uint8_t     address;      ///< Its USB address (for xHCI, its slot).
    uint8_t     bus_address;  ///< xHCI: the USB address the controller gave it, which hubs' requests name; else 0.
    uint8_t     speed;
    uint8_t     root_port;    ///< The controller's port it hangs from, from 1.
    uint32_t    route;        ///< xHCI's route string: the hub ports below the root port, four bits each.
    uint8_t     depth;        ///< 0 on a root port.
    usb_device *parent;       ///< The hub it hangs from, NULL on a root port.
    uint8_t     parent_port;  ///< Its port on that hub.
    bool        gone;

    usb_device_descriptor descriptor;
    uint8_t              *config;  ///< The whole configuration descriptor.
    uint16_t              config_length;

    // Hubs.
    bool        hub;
    uint8_t     hub_ports;
    bool        multi_tt;
    uint8_t     tt_think_time;
    usb_device *children[USB_MAX_CHILDREN + 1];

    // For LS and FS devices behind a HS hub: that hub (whose transaction translator splits their transfers) and port.
    usb_device *tt_hub;
    uint8_t     tt_port;

    usb_driver_instance *drivers[8];
    char                 name[24];  ///< For the log: "usb3:1.2".
};

/**
 * The transfers below go to the device's host controller.
 *
 * A control transfer on endpoint 0: @p length bytes to or from @p data, by the request type's direction.
 * @return The bytes moved, or -1 on an error or a stall.
 */
int usb_control(usb_device *device, uint8_t request_type, uint8_t request, uint16_t value, uint16_t index, void *data,
                uint16_t length);

/// Milliseconds usb_control waits for a control transfer.
#define USB_CONTROL_TIMEOUT 2000

/**
 * Milliseconds a device is left alone after its port's reset, before its first request. The specification's reset
 * recovery (TRSTRCY) is 10, but some devices take longer to be ready: a full speed mouse (258a:1007) left its first
 * request unanswered after 25, and answered it at once after 40. Linux gives 50 too.
 */
#define USB_RESET_RECOVERY 50

/** usb_control, waiting at most @p timeout milliseconds: for requests a device may never answer. */
int usb_control_timeout(usb_device *device, uint8_t request_type, uint8_t request, uint16_t value, uint16_t index,
                        void *data, uint16_t length, uint32_t timeout);

/**
 * Makes an endpoint of the configuration usable. A bulk endpoint gets the streams its @c streams asks for, as far as
 * it and the controller have them: usb_streams() says how many it got.
 */
bool usb_configure_endpoint(usb_device *device, const usb_endpoint *endpoint);

/** The streams a bulk endpoint was configured with: stream IDs 1 to that many. 0 without streams. */
uint16_t usb_streams(usb_device *device, uint8_t endpoint);

/**
 * A bulk (or interrupt) transfer on an endpoint, waiting at most @p timeout milliseconds.
 * @return The bytes moved, or -1 on an error (a stall is cleared, see usb_clear_halt), -2 on a timeout.
 */
int usb_transfer(usb_device *device, uint8_t endpoint, void *data, uint32_t length, uint32_t timeout);

/**
 * Bulk transfers on different endpoints, queued in the order of @p list at once and waited for together, at most
 * @p timeout milliseconds: the first one's end ends the group, and those that have not ended with it are cancelled.
 * Each one's result goes to its @c moved. Only controllers with streams have it, the transfers of a stream needing
 * it: USB Attached SCSI queues a command's status, its data and the command itself together.
 * @return The first one's result: the bytes it moved, -1 on an error, -2 on a timeout.
 */
int usb_transfers(usb_device *device, usb_bulk *list, unsigned count, uint32_t timeout);

/**
 * Starts an isochronous stream on an isochronous endpoint that usb_configure_endpoint() made usable, with the device in
 * the alternate setting that has it: each packet of @p stream is handed to its callback, USB_ISO_FRESH, then queued,
 * one each service interval of the endpoint from a few (micro)frames on; each one that ends is handed to the callback
 * and queued again after the others, until usb_iso_stop(). A stream stopped and started again goes on with the packets
 * still queued. Never waits, so that a sound card's start may call it with interrupts off.
 * @return False when the controller has no isochronous transfers, the endpoint is not configured for them, or the
 * packets are too many or too large for it.
 */
bool usb_iso_start(usb_device *device, const usb_iso_stream *stream);

/** Stops an endpoint's isochronous stream: its callback is not called again once this returns. Never waits. */
void usb_iso_stop(usb_device *device, uint8_t endpoint);

/** Clears a halted endpoint: the controller's state and the device's (CLEAR_FEATURE ENDPOINT_HALT). */
bool usb_clear_halt(usb_device *device, uint8_t endpoint);

/**
 * Keeps reading an IN endpoint, @p length bytes at a time (a transfer ends at a short packet too), calling @p callback
 * with each report. An endpoint already listened to is refused.
 */
bool usb_listen(usb_device *device, uint8_t endpoint, uint16_t length, usb_report_callback callback, void *context);

/** Attaches the drivers of a newly addressed device's configuration; called by the core and by hubs. */
void usb_attach(usb_device *device);

/**
 * Addresses a device that a hub port or a root port has just reset: its address, descriptors, configuration, then
 * its drivers. NULL when it does not answer.
 */
usb_device *usb_enumerate(usb_host *host, usb_device *parent, uint8_t port, uint8_t speed);

/** Describes the @p index th device attached, for DOS64_SYS_USB_DEVICE: false past the last (D174). */
bool usb_describe(uint32_t index, dos64_usb_device_info *info);

/** Detaches a device and those below it, and lets its controller forget it. */
void usb_remove(usb_device *device);

/** Whether a port's device is to be enumerated now. */
bool usb_port_may_try(const usb_port_retry *retry);

/** Counts an enumeration of a port's device, named @p name for the log, that @p worked or not. */
void usb_port_tried(usb_port_retry *retry, bool worked, const char *name);

/** Class drivers: each looks at an interface and takes it when it is theirs. */
bool usb_hub_probe(usb_device *device, const usb_interface *interface);
bool usb_hid_probe(usb_device *device, const usb_interface *interface);

/** Takes a HID interface that is a graphics tablet's: a digitizer with a pen, or a Wacom tablet of Wacom's protocol. */
bool usb_tablet_probe(usb_device *device, const usb_interface *interface, const usb_endpoint *in);
bool usb_storage_probe(usb_device *device, const usb_interface *interface);

/** Takes a Bluetooth controller's interfaces (E0h/01h/01h), for the kernel's Bluetooth layer (D358). */
bool usb_bluetooth_probe(usb_device *device, const usb_interface *interface);

/** Joysticks and gamepads (D349): a HID interface whose report descriptor has one, and Xbox controllers. */
bool usb_hid_joystick_probe(usb_device *device, const usb_interface *interface, const usb_endpoint *in);
bool usb_xbox_probe(usb_device *device, const usb_interface *interface);
/**
 * Frees the buffer of the transaction translator that splits a full or low speed device's control transfers, after
 * one failed or was given up on: a split transaction left in it can keep the device's endpoint 0 from answering.
 */
void usb_hub_clear_tt(usb_device *device);
/** Reads the user's own mass storage quirks, LOADER.INI's usb-storage.quirks= (D346): before USB starts. */
void usb_storage_user_quirks(const char *setting);

/** Offers interface @p index of @p device to the loadable drivers, or keeps it for one that comes later (D138). */
bool usb_loadable_probe(usb_device *device, unsigned index, const usb_interface *interface);

/** Forgets the interfaces of a device that went away that no driver took. */
void usb_loadable_forget(usb_device *device);

#endif  // DOS64_DRIVERS_USB_CORE_H