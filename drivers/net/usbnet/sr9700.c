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
 * @file sr9700.c
 * @brief SR9700.SYS: CoreChip's SR9700 USB 1.1 Ethernet chip, a relative of Davicom's DM9601.
 *
 * Written for DOS64 from Davicom's DM9601 datasheet and from what Linux's sr9700 driver (GPL-2.0-only), read as a
 * reference only, shows of how the SR9700 differs: its registers through three vendor requests, its address in the
 * registers the chip loads from its EEPROM, a PHY reached only through its reset, at 10 Mbit/s and half duplex, no
 * multicast filter, a 3-byte header before each received frame and its CRC after it, and a 2-byte header before each
 * frame sent. The chip's start, receiver and headers are sr9700chip.c's; the endpoints, the receive ring, the poll and
 * the link timer are the common part's (usbnet.c).
 *
 * The link comes from the network status register, which the interrupt IN endpoint gives each time it changes;
 * until a status has come, and when the endpoint cannot be listened to, the register is read each second.
 *
 * Devices with the chip's virtual CD (0fe6:9702) have it as interface 0, and the chip as interface 1.
 */

#define DRV_NAME "sr9700"

#include "sr9700.h"
#include "usbnet.h"

const char dos64_link_name[] = "SR9700";

/** The chip's own state, in u->chip_state. */
struct sr9700_state
{
    volatile u8   nsr;       ///< The network status register, as the interrupt endpoint last gave it.
    volatile bool reported;  ///< The interrupt endpoint has given a status.
    bool          link;      ///< The link was up at the last look.
};

static int bus_read(void *context, u8 reg, void *data, u16 length)
{ return usbnet_read(context, SR9700_READ_REGISTERS, 0, reg, data, length); }

static int bus_write(void *context, u8 reg, const void *data, u16 length)
{ return usbnet_write(context, SR9700_WRITE_REGISTERS, 0, reg, data, length); }

static int bus_write1(void *context, u8 reg, u8 value)
{ return usbnet_write(context, SR9700_WRITE_REGISTER, value, reg, NULL, 0); }

static void bus_sleep(void *context, unsigned ms)
{
    (void)context;
    msleep(ms);
}

static sr9700_bus bus_of(struct usbnet *u)
{ return (sr9700_bus){.context = u, .read = bus_read, .write = bus_write, .write1 = bus_write1, .sleep = bus_sleep}; }

static void sr9700_set_rx_mode(struct usbnet *u)
{
    sr9700_bus bus = bus_of(u);

    // The chip has no multicast filter: every group passes, as in the other chips' modules, and the stack sorts them.
    if(!sr9700_set_receiver(&bus, u->netdev->flags & IFF_PROMISC, true))
        dev_warn(&u->dev, "the receive filter cannot be set");
}

static int sr9700_change_address(struct usbnet *u, const u8 *mac)
{
    sr9700_bus bus = bus_of(u);

    return sr9700_set_address(&bus, mac) ? 0 : -EIO;
}

static int sr9700_init(struct usbnet *u, u8 *mac)
{
    struct sr9700_state *s   = usbnet_state(u, struct sr9700_state);
    sr9700_bus           bus = bus_of(u);

    memset(s, 0, sizeof(*s));

    switch(sr9700_start(&bus, mac))
    {
        case SR9700_STARTED:
            break;
        case SR9700_NO_RESET:
            dev_err(&u->dev, "the chip does not answer");
            return -EIO;
        case SR9700_STILL_RESET:
            dev_err(&u->dev, "the chip does not leave its reset");
            return -EIO;
        case SR9700_NO_ADDRESS:
            dev_err(&u->dev, "the chip gives no address");
            return -EIO;
        case SR9700_NO_PHY:
            dev_err(&u->dev, "the chip's PHY cannot be reset");
            return -EIO;
    }

    if(!is_valid_ether_addr(mac))
    {
        dev_warn(&u->dev, "the chip has no valid address: a random address is used");
        eth_random_addr(mac);

        if(!sr9700_set_address(&bus, mac))
        {
            dev_err(&u->dev, "the chip takes no address");
            return -EIO;
        }
    }

    if(!sr9700_set_receiver(&bus, false, true))
    {
        dev_err(&u->dev, "the receiver cannot be started");
        return -EIO;
    }

    dev_info(&u->dev, "CoreChip SR9700, full speed USB, address %02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2],
             mac[3], mac[4], mac[5]);
    return 0;
}

/** Hands one frame to the stack: the context is the device and its poll. */
struct delivery
{
    struct usbnet      *u;
    struct napi_struct *napi;
};

static void deliver(void *context, const uint8_t *frame, uint32_t length)
{
    struct delivery *d = context;

    usbnet_deliver(d->u, d->napi, frame, length);
}

static void sr9700_receive(struct usbnet *u, struct napi_struct *napi, const u8 *data, u32 length)
{
    struct delivery  d      = {u, napi};
    sr9700_rx_counts counts = {0};

    sr9700_unpack(data, length, deliver, &d, &counts);

    struct net_device_stats *stats = &u->netdev->stats;

    stats->rx_errors += counts.errors + counts.lost;
    stats->rx_crc_errors += counts.crc_errors;
    stats->rx_fifo_errors += counts.fifo_errors;
    stats->rx_length_errors += counts.length_errors;
}

static unsigned sr9700_wrap(struct usbnet *u, const u8 *frame, unsigned length)
{ return sr9700_pack(u->tx, sizeof(u->tx), frame, length, u->out_max_packet); }

/** The interrupt endpoint's status, in the interrupt: its network status register is kept for sr9700_link(). */
static void sr9700_status_received(struct usbnet *u, const u8 *data, u32 length)
{
    struct sr9700_state *s = usbnet_state(u, struct sr9700_state);
    u8                   nsr;

    if(!sr9700_status(data, length, &nsr)) return;

    s->nsr      = nsr;
    s->reported = true;
}

/** Whether the link is up: from the interrupt endpoint's last status, or from the register until one has come. */
static bool sr9700_link(struct usbnet *u)
{
    struct sr9700_state *s = usbnet_state(u, struct sr9700_state);
    u8                   nsr;

    if(s->reported)
        nsr = s->nsr;
    else if(bus_read(u, SR9700_NSR, &nsr, 1) != 1)
        return s->link;

    bool link = nsr & SR9700_NSR_LINK;

    if(link && !s->link)
        dev_info(&u->dev, "link up at 10 Mbit/s, half duplex");
    else if(!link && s->link)
        dev_info(&u->dev, "link down");

    s->link = link;
    return link;
}

static const struct usbnet_chip sr9700 = {
    .rx_size       = 4096,  // Several frames a transfer; 4096 is the most a full speed device is listened to with.
    .init          = sr9700_init,
    .receive       = sr9700_receive,
    .wrap          = sr9700_wrap,
    .set_rx_mode   = sr9700_set_rx_mode,
    .link          = sr9700_link,
    .set_address   = sr9700_change_address,
    .status_length = SR9700_STATUS_LENGTH,
    .status        = sr9700_status_received,
};

/** The devices: the chip alone, and the chip behind its virtual CD, which is interface 0. */
static const struct usbnet_match devices[] = {
    {0x0FE6, 0x9700, &sr9700, 0, "CoreChip SR9700 USB Ethernet"},
    {0x0FE6, 0x9702, &sr9700, USBNET_INTERFACE(1), "CoreChip SR9700 USB Ethernet"},
    {0},
};

/// The chips' IDs go in the .SYS for INSTALLHW (D175).
DOS64_DRIVER_HWIDS(DOS64_HWIDS_USB_ID, devices);

const struct usbnet_module usbnet_module = {
    .chips   = devices,
    .waiting = "CoreChip SR9700 USB Ethernet adapters",
};