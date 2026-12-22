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
 * @file usbnet.h
 * @brief What USBNET.SYS's common part shares with its vendors' chips: the device, and each chip's operations.
 *
 * The common part (usbnet.c) finds the device, sets up its bulk endpoints, keeps its bulk IN endpoint listening into a
 * ring, polls it through NAPI, sends frames, asks for the link each second, and frees it all on unplugging. A vendor's
 * chip (ASIX, Realtek) gives the rest through a usbnet_chip: its start, its headers around the frames, its receive
 * filter and its link. Each module, USBNET.SYS for the classes, IPHETH.SYS for iPhones and one per vendor's family of
 * chips, links the common part with its own file, which says what it takes in a usbnet_module.
 */

#ifndef DOS64_USBNET_H
#define DOS64_USBNET_H

#include <linux/etherdevice.h>
#include <linux/netdevice.h>
#include <linux/timer.h>

#define USBNET_TRANSFER 2048  ///< The most a class device's bulk IN transfer brings, and the transmit buffer's size.
#define USBNET_RX_SLOTS 16

/** Vendor requests on endpoint 0, to the device. */
#define USBNET_VENDOR_IN  0xC0
#define USBNET_VENDOR_OUT 0x40

/** The common MII registers and bits, which the chips reach through their own requests. */
#define USBNET_MII_BMCR           0x00
#define USBNET_MII_BMSR           0x01
#define USBNET_MII_ADVERTISE      0x04
#define USBNET_MII_LPA            0x05
#define USBNET_MII_CTRL1000       0x09
#define USBNET_MII_STAT1000       0x0A
#define USBNET_BMCR_RESET         0x8000
#define USBNET_BMCR_ANENABLE      0x1000
#define USBNET_BMCR_ANRESTART     0x0200
#define USBNET_BMSR_LSTATUS       0x0004
#define USBNET_ADVERTISE_ALL      0x01E1  ///< 10 and 100 Mbit/s, half and full duplex, IEEE 802.3.
#define USBNET_ADVERTISE_PAUSE    0x0C00  ///< Symmetric and asymmetric pause.
#define USBNET_ADVERTISE_1000FULL 0x0200
#define USBNET_ADVERTISE_1000HALF 0x0100

struct usbnet;

/** A vendor's chip: what the common part cannot do for it. Every operation runs where a control transfer may wait. */
struct usbnet_chip
{
    /// Bytes a bulk IN transfer brings at most: the size of a receive slot (at most 16384).
    u32 rx_size;

    /// Brings the chip up once its endpoints are set: resets it, reads its address into @p mac, starts its PHY and
    /// its receiver. 0, or a negative error, which the log has explained.
    int (*init)(struct usbnet *u, u8 *mac);

    /// Takes the frames out of one bulk IN transfer, giving each to usbnet_deliver(), in the poll.
    void (*receive)(struct usbnet *u, struct napi_struct *napi, const u8 *data, u32 length);

    /// Puts frame @p frame of @p length bytes in u->tx with the chip's headers: the transfer's length, or 0 when it
    /// does not fit. A transfer that is a whole number of packets is ended by the chip as it needs.
    unsigned (*wrap)(struct usbnet *u, const u8 *frame, unsigned length);

    /// Sets the receive filter: every multicast group, and promiscuous when netdev->flags says so.
    void (*set_rx_mode)(struct usbnet *u);

    /// Asked each second: whether the link is up. It may log the speed when the link comes up.
    bool (*link)(struct usbnet *u);

    /// Writes the address the chip takes frames for, which NET.CFG's NODE ADDRESS gives: 0, or a negative error. NULL
    /// for a chip whose address cannot be changed, which keeps its own.
    int (*set_address)(struct usbnet *u, const u8 *mac);

    /// Bytes the interrupt IN endpoint's status has, which the common part listens to when the chip gives status():
    /// 0 for a chip whose interrupt endpoint is not used.
    u16 status_length;

    /// The interrupt IN endpoint's status, in the interrupt: the chip may only keep what it needs for link(). NULL
    /// for a chip whose interrupt endpoint is not used.
    void (*status)(struct usbnet *u, const u8 *data, u32 length);
};

/** A device a chip takes, by its USB vendor and product. */
struct usbnet_match
{
    u16                       vendor, product;
    const struct usbnet_chip *chip;
    u32                       flags;  ///< The chip's own, bits 0 to 23: its model, quirks; USBNET_INTERFACE().
    const char               *card;   ///< The card's name, as the driver announces it.
};

/// In a usbnet_match's flags: the interface the chip is, for a device whose interface 0 is another function (such as
/// a CD of drivers); without it, the chip is interface 0.
#define USBNET_INTERFACE(n)        ((u32)(n) << 24)
#define USBNET_INTERFACE_OF(flags) ((u8)((flags) >> 24))

// It starts with the IDs, as INSTALLHW reads DOS64_HWIDS_USB_ID tables (D175).
_Static_assert(offsetof(struct usbnet_match, product) == 2, "usbnet_match starts with the USB IDs");

struct usbnet
{
    struct net_device        *netdev;
    struct device             dev;
    struct napi_struct        napi;
    dos64_usb_device         *usb;
    char                      name[24];
    bool                      ecm;             ///< CDC-ECM: bare frames; else RNDIS.
    bool                      ncm;             ///< CDC-NCM: frames in NCM transfer blocks.
    bool                      apple;           ///< An iPhone's USB Ethernet: frames behind 2 bytes of padding.
    const struct usbnet_chip *chip;            ///< A vendor's chip, or NULL for the classes above.
    u32                       chip_flags;      ///< The match's flags, without USBNET_INTERFACE().
    u64                       chip_state[32];  ///< The chip's own state, 256 bytes.
    struct timer_list         carrier_timer;
    u8                        control_interface;
    bool                      logged_rx;         ///< The first frame received is in the log.
    int                       carrier_reply;     ///< The iPhone's last answer, to log when it changes.
    u8                        mac_string;        ///< ECM and NCM: the string descriptor with the address.
    u8                        ncm_capabilities;  ///< The NCM functional descriptor's bmNetworkCapabilities.
    u32                       ncm_out_max;       ///< NCM: the largest block the device takes.
    u16                       ncm_out_divisor, ncm_out_remainder, ncm_out_alignment;
    u16                       ncm_sequence;
    u8                        in, out;        ///< The data interface's bulk endpoints.
    u16                       in_max_packet;  ///< 1024 on a SuperSpeed device, 512 at high speed, 64 at full speed.
    u16                       out_max_packet;
    u32                       request_id;
    bool                      up;
    u8                       *rx;       ///< USBNET_RX_SLOTS slots of rx_size bytes.
    u32                       rx_size;  ///< Bytes a receive slot holds: what a bulk IN transfer brings at most.
    u32                       rx_length[USBNET_RX_SLOTS];
    volatile unsigned         rx_head, rx_tail;
    u8                        tx[USBNET_TRANSFER];
    u8                        response[1024];
};

/** The chip's state in u->chip_state, as @p type. */
#define usbnet_state(u, type)                                                           \
    ({                                                                                  \
        _Static_assert(sizeof(type) <= sizeof((u)->chip_state), #type " is too large"); \
        (type *)(u)->chip_state;                                                        \
    })

/** Hands a frame to the stack, in the poll. */
void usbnet_deliver(struct usbnet *u, struct napi_struct *napi, const u8 *frame, u32 length);

static inline u16 usbnet_get16(const u8 *p) { return (u16)(p[0] | p[1] << 8); }

static inline u32 usbnet_get32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

static inline void usbnet_put16(u8 *p, u16 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
}

static inline void usbnet_put32(u8 *p, u32 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}

/** A vendor request from the device: the bytes read, or a negative number. */
static inline int usbnet_read(struct usbnet *u, u8 request, u16 value, u16 index, void *data, u16 length)
{ return dos64k_usb_control(u->usb, USBNET_VENDOR_IN, request, value, index, data, length); }

/** A vendor request to the device: the bytes written (0 with no data), or a negative number. */
static inline int usbnet_write(struct usbnet *u, u8 request, u16 value, u16 index, const void *data, u16 length)
{ return dos64k_usb_control(u->usb, USBNET_VENDOR_OUT, request, value, index, (void *)data, length); }

/**
 * What a module made from the common part takes, which its own file defines: USBNET.SYS the classes, IPHETH.SYS
 * iPhones, and each vendor's module (ASIX.SYS, AX88179.SYS, RTL8152.SYS) its chips' devices. The file defines
 * dos64_link_name too.
 */
struct usbnet_module
{
    bool                       classes;  ///< RNDIS, CDC-ECM and CDC-NCM.
    bool                       apple;    ///< iPhones' USB tethering, Apple's own interface (FF/FD/01).
    const struct usbnet_match *chips;    ///< Ended by an entry with no chip; NULL for none.
    const char                *waiting;  ///< What the module waits for, as it says when it loads.

    /// iPhones' management interface (FF/FE/02), which IPHETH.SYS takes for usbmux: its probe, and its disconnect,
    /// called for every device the module took an interface of; NULL in the other modules.
    bool (*management_probe)(dos64_usb_device *usb, const dos64_usb_interface *interface);
    void (*management_disconnect)(dos64_usb_device *usb);

    /// The oldest driver ABI the module works with: 6 brought USB devices, 14 dos64k_vformat(), which IPHETH.SYS's
    /// mbedTLS uses. 0 for 6.
    u32 abi;

    /// Adds the module's character device as it loads, as IPHETH.SYS's IPHETH$: false when it cannot; may be NULL.
    bool (*load)(void);
};

extern const struct usbnet_module usbnet_module;

/** IPHETH.SYS's iPhones' management interfaces (iphone.c). */
bool iphone_probe(dos64_usb_device *usb, const dos64_usb_interface *interface);
void iphone_disconnect(dos64_usb_device *usb);
bool iphone_add_device(void);

/** IPHETH.SYS's random bytes, as mbedTLS's generators give them (random.c): 0, or an error. */
int iphone_random(void *context, unsigned char *out, size_t length);

#endif