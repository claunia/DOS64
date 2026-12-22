// SPDX-License-Identifier: ISC
/*
 * This file is part of DOS64.
 * Copyright (c) 2013 Yojiro UO <yuo@openbsd.org>
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
/**
 * @file ax88179.c
 * @brief AX88179.SYS: ASIX's AX88179 and AX88178A USB 3.0 Gigabit Ethernet chips, and their OEM clones.
 *
 * Ported from OpenBSD's axen(4) driver (if_axen.c 1.34, ISC license, by Yojiro UO) to DOS64's USB network common part
 * (usbnet.c): the chip's set-up, its bulk IN aggregation, its receive and transmit headers and its medium mode are
 * axen's; the endpoints, the receive ring, the poll and the link timer are the common part's. The register numbers
 * and bits come from axen's if_axenreg.h, written here anew. The AX88179A and the AX88772D, which answer with the
 * AX88179's identifiers and are told apart by the device's release number, are handled as axen handles them.
 *
 * Left out: checksum offload (the chip is told to do none), VLAN tags, jumbo frames, the multicast hash (every group
 * is accepted), the interrupt endpoint and power management. The PHY is driven with the standard MII registers instead
 * of OpenBSD's mii(4) layer: auto-negotiation of every speed, and the link's speed and duplex resolved from what both
 * ends advertise.
 *
 * Untested on hardware.
 */

#define DRV_NAME "ax88179"

#include "usbnet.h"

const char dos64_link_name[] = "AX88179";

/** The vendor requests: the MAC's registers, the PHY's, and the EEPROM's words. wIndex is the length. */
#define AX_REQUEST_MAC    0x01
#define AX_REQUEST_PHY    0x02
#define AX_REQUEST_EEPROM 0x04

/** The PHY's address on the chip's MII bus. */
#define AX_PHY 0x03

/** The MAC's registers, reached through AX_REQUEST_MAC, and their bits. */
#define AX_UPLINK             0x02  ///< The speed the chip's USB link runs at.
#define AX_UPLINK_FULL        0x01
#define AX_UPLINK_HIGH        0x02
#define AX_UPLINK_SUPER       0x04
#define AX_GENERAL_STATUS     0x03
#define AX_GENERAL_STATUS_UA2 0x04  ///< Clear on the first revision, UA1; set on UA2.
#define AX_UNKNOWN_05         0x05  ///< Read by axen at start, for a reason it does not give.
#define AX_RX_CONTROL         0x0B  ///< 2 bytes.
#define AX_RX_PROMISCUOUS     0x0001
#define AX_RX_ALL_MULTICAST   0x0002
#define AX_RX_AUTO_BURST      0x0008
#define AX_RX_BROADCAST       0x0010
#define AX_RX_MULTICAST       0x0020
#define AX_RX_START           0x0080
#define AX_RX_DROP_CRC_ERRORS 0x0100
#define AX_RX_ALIGN_IP        0x0200  ///< The 2 bytes ahead of each frame, which align its IP header.
#define AX_NODE_ID            0x10    ///< 6 bytes: the station address.
#define AX_MULTICAST_FILTER   0x16    ///< 8 bytes: the multicast hash.
#define AX_MEDIUM             0x22    ///< 2 bytes.
#define AX_MEDIUM_GIGABIT     0x0001
#define AX_MEDIUM_FULL_DUPLEX 0x0002
#define AX_MEDIUM_ALWAYS_ONE  0x0004
#define AX_MEDIUM_125MHZ      0x0008
#define AX_MEDIUM_RX_FLOW     0x0010
#define AX_MEDIUM_TX_FLOW     0x0020
#define AX_MEDIUM_RECEIVE     0x0100
#define AX_MEDIUM_100MBIT     0x0200
#define AX_MONITOR            0x24
#define AX_MONITOR_NONE       0x00
#define AX_MONITOR_MAGIC      0x04
#define AX_MONITOR_PME_HIGH   0x20
#define AX_MONITOR_PME_PUSH   0x40
#define AX_PHY_POWER          0x26  ///< 2 bytes: the PHY's power and reset.
#define AX_PHY_POWER_ON       0x0020
#define AX_PHY_POWER_DETACH   0x1000
#define AX_UNKNOWN_28         0x28  ///< Set to 1 by axen before it starts the receiver, for a reason it does not give.
#define AX_BULK_IN_QUEUE      0x2E  ///< 5 bytes: how the chip batches frames into bulk IN transfers.
#define AX_CLOCK              0x33
#define AX_CLOCK_BCS          0x01
#define AX_CLOCK_ACS          0x02
#define AX_CLOCK_ULR          0x08
#define AX_RX_CHECKSUM        0x34
#define AX_TX_CHECKSUM        0x35
#define AX_PAUSE_HIGH         0x54
#define AX_PAUSE_LOW          0x55

/** The EEPROM's word with the auto detach setting, reached through AX_REQUEST_EEPROM. */
#define AX_EEPROM_DETACH         0x43
#define AX_EEPROM_DETACH_DISABLE 0x0100

/** A received frame's header: its length, from bit 16, and its errors. */
#define AX_RXHDR_LENGTH(h)  (((h) >> 16) & 0x1FFF)
#define AX_RXHDR_DROP_ERROR 0x80000000U
#define AX_RXHDR_CRC_ERROR  0x20000000U
#define AX_RX_MAGIC         0xEE  ///< The 2 bytes ahead of each frame.
#define AX_RX_PACKETS_MAX   200   ///< More frames than this in a transfer is taken for garbage, as axen does.
#define AX_TX_HEADER        8
#define AX_TX_PADDING       0x80008000U  ///< The second word of the empty header that ends a transfer.

/** The MII bits usbnet.h does not have: auto-negotiation done, and the partner's gigabit abilities. */
#define MII_BMSR_ANEGCOMPLETE 0x0020
#define MII_STAT1000_FULL     0x0800
#define MII_STAT1000_HALF     0x0400

/** The chips, in usbnet_match.flags; the AX88179A and the AX88772D are known by the device's release number. */
#define AX88178A 0x0001
#define AX88179  0x0002
#define AX88179A 0x0004
#define AX88772D 0x0008

/** The chip's own state, in u->chip_state. */
struct ax88179_state
{
    u32  flags;        ///< The chip, AX88178A to AX88772D.
    bool link;         ///< The link was up at the last look, and the medium mode is set for it.
    u16  speed;        ///< Its speed, in Mbit/s.
    bool full_duplex;  ///< Its duplex.
};

/** Reads @p length bytes of the MAC's register @p reg: 0, or -EIO. */
static int mac_read(struct usbnet *u, u8 reg, void *data, u16 length)
{ return usbnet_read(u, AX_REQUEST_MAC, reg, length, data, length) == length ? 0 : -EIO; }

/** Writes @p length bytes to the MAC's register @p reg: 0, or -EIO. */
static int mac_write(struct usbnet *u, u8 reg, const void *data, u16 length)
{ return usbnet_write(u, AX_REQUEST_MAC, reg, length, data, length) == length ? 0 : -EIO; }

static int mac_read8(struct usbnet *u, u8 reg, u8 *value) { return mac_read(u, reg, value, 1); }

static int mac_write8(struct usbnet *u, u8 reg, u8 value) { return mac_write(u, reg, &value, 1); }

static int mac_read16(struct usbnet *u, u8 reg, u16 *value)
{
    u8 b[2];

    if(mac_read(u, reg, b, 2)) return -EIO;

    *value = usbnet_get16(b);
    return 0;
}

static int mac_write16(struct usbnet *u, u8 reg, u16 value)
{
    u8 b[2];

    usbnet_put16(b, value);
    return mac_write(u, reg, b, 2);
}

/** Reads the PHY's register @p reg: its value, or -1. */
static int phy_read(struct usbnet *u, u8 reg)
{
    u8 b[2];

    if(usbnet_read(u, AX_REQUEST_PHY, AX_PHY, reg, b, 2) != 2)
    {
        dev_warn(&u->dev, "the PHY's register %u cannot be read", reg);
        return -1;
    }

    return usbnet_get16(b);
}

static void phy_write(struct usbnet *u, u8 reg, u16 value)
{
    u8 b[2];

    usbnet_put16(b, value);

    if(usbnet_write(u, AX_REQUEST_PHY, AX_PHY, reg, b, 2) != 2)
        dev_warn(&u->dev, "the PHY's register %u cannot be written", reg);
}

static const char *chip_name(u32 flags)
{
    if(flags & AX88178A) return "AX88178A";

    if(flags & AX88179) return "AX88179";

    if(flags & AX88772D) return "AX88772D";

    return "AX88179A";
}

/**
 * Sets the chip up, as axen's axen_ax88179_init() does: powers its PHY, sets its clocks, its bulk IN batching, its
 * address, its pause watermarks, its receiver and its medium. 0, or a negative error, which the log has explained.
 */
static int chip_setup(struct usbnet *u, const u8 *mac)
{
    struct ax88179_state *s = usbnet_state(u, struct ax88179_state);
    u8                    value, status, uplink;
    u16                   word;

    // axen reads this register first and does nothing with it; it is read here too, in case the chip wants it.
    mac_read8(u, AX_UNKNOWN_05, &value);

    if(mac_read8(u, AX_GENERAL_STATUS, &status))
    {
        dev_err(&u->dev, "the chip does not answer");
        return -EIO;
    }

    // The PHY is powered off, then on.
    mac_write16(u, AX_PHY_POWER, 0);
    mac_write16(u, AX_PHY_POWER, AX_PHY_POWER_ON);
    msleep(200);

    mac_write8(u, AX_CLOCK, AX_CLOCK_ACS | AX_CLOCK_BCS);
    msleep(100);

    mac_write8(u, AX_MONITOR, AX_MONITOR_NONE);

    // Unless the EEPROM says otherwise, the chip may detach itself from the bus.
    u8 eeprom[2];

    word = usbnet_read(u, AX_REQUEST_EEPROM, AX_EEPROM_DETACH, 2, eeprom, 2) == 2 ? usbnet_get16(eeprom) : 0xFFFF;

    if(word != 0xFFFF && !(word & AX_EEPROM_DETACH_DISABLE))
    {
        mac_write8(u, AX_CLOCK, 0);
        mac_write8(u, AX_CLOCK, AX_CLOCK_ULR);
        msleep(100);

        u16 power = 0;

        mac_read16(u, AX_PHY_POWER, &power);
        power |= AX_PHY_POWER_DETACH;
        mac_write16(u, AX_PHY_POWER, power);
        msleep(200);
        dev_info(&u->dev, "auto detach enabled (%04x)", power);
    }

    // The bulk IN queue: a control byte, a timer of 2 bytes, the buffer's size in KiB less one, and the inter-frame
    // gap. The chip gathers frames into one transfer until the timer runs out or the buffer is full. axen asks for 8
    // KiB at full speed, 16 KiB at high speed and 24 KiB at SuperSpeed, into transfers of the same size; a receive slot
    // here holds 16 KiB, which the kernel can listen with behind EHCI as well as xHCI. The buffer is set to 14 KiB at
    // high speed and SuperSpeed, so that the frame that crosses the limit, its header and the table of headers at the
    // end still fit the slot whether the chip counts the buffer as its size or as its size and one more KiB. axen's
    // timers are kept; full speed keeps axen's 8 KiB.
    u8 queue[5];

    if(mac_read8(u, AX_UPLINK, &uplink))
    {
        dev_err(&u->dev, "the chip does not tell its USB speed");
        return -EIO;
    }

    switch(uplink)
    {
        case AX_UPLINK_FULL:
            queue[0] = 0x07;
            queue[1] = 0xCC;
            queue[2] = 0x4C;
            queue[3] = 8 - 1;
            queue[4] = 0x08;
            break;
        case AX_UPLINK_HIGH:
            queue[0] = 0x07;
            queue[1] = 0x02;
            queue[2] = 0xA0;
            queue[3] = 14 - 1;
            queue[4] = 0xFF;
            break;
        case AX_UPLINK_SUPER:
            queue[0] = 0x07;
            queue[1] = 0x4F;
            queue[2] = 0x00;
            queue[3] = 14 - 1;
            queue[4] = 0xFF;
            break;
        default:
            dev_err(&u->dev, "the chip tells an unknown USB speed (%02x)", uplink);
            return -EIO;
    }

    mac_write(u, AX_BULK_IN_QUEUE, queue, sizeof(queue));
    mac_write(u, AX_NODE_ID, mac, ETH_ALEN);

    // The watermarks of the receive buffer at which the chip sends pause frames and stops sending them.
    mac_write8(u, AX_PAUSE_LOW, 0x34);
    mac_write8(u, AX_PAUSE_HIGH, 0x52);

    // No checksum offload, either way.
    mac_write8(u, AX_RX_CHECKSUM, 0);
    mac_write8(u, AX_TX_CHECKSUM, 0);

    mac_write16(u, AX_RX_CONTROL,
                AX_RX_ALIGN_IP | AX_RX_DROP_CRC_ERRORS | AX_RX_AUTO_BURST | AX_RX_MULTICAST | AX_RX_ALL_MULTICAST |
                    AX_RX_START);

    mac_write8(u, AX_MONITOR, AX_MONITOR_PME_PUSH | AX_MONITOR_PME_HIGH | AX_MONITOR_MAGIC);

    // Gigabit, full duplex, until the link says otherwise.
    mac_write16(u, AX_MEDIUM,
                AX_MEDIUM_GIGABIT | AX_MEDIUM_FULL_DUPLEX | AX_MEDIUM_ALWAYS_ONE | AX_MEDIUM_RX_FLOW |
                    AX_MEDIUM_TX_FLOW | AX_MEDIUM_RECEIVE);
    msleep(100);

    // axen's PHY quirk: page 5's register 12 is cleared, and bit 7 is set in its register 1, then page 0 is selected
    // again. axen keeps the value it reads in a byte, so the register's high byte is written as 0; so it is here.
    phy_write(u, 0x1F, 0x0005);
    phy_write(u, 0x0C, 0x0000);

    int quirk = phy_read(u, 0x01);

    if(quirk >= 0) phy_write(u, 0x01, (u16)((u8)quirk | 0x80));

    phy_write(u, 0x1F, 0x0000);

    dev_info(&u->dev, "ASIX %s, revision %s, %s USB", chip_name(s->flags),
             status & AX_GENERAL_STATUS_UA2 ? "UA2" : "UA1",
             uplink == AX_UPLINK_SUPER  ? "SuperSpeed"
             : uplink == AX_UPLINK_HIGH ? "high speed"
                                        : "full speed");
    return 0;
}

/** Sets the receive filter, as axen's axen_iff() does: broadcast, every multicast group, and promiscuous if asked. */
static void ax88179_set_rx_mode(struct usbnet *u)
{
    u16 control = 0;

    if(mac_read16(u, AX_RX_CONTROL, &control))
    {
        dev_warn(&u->dev, "the receive filter cannot be read");
        return;
    }

    control &= (u16) ~(AX_RX_ALL_MULTICAST | AX_RX_MULTICAST | AX_RX_PROMISCUOUS);
    control |= AX_RX_BROADCAST | AX_RX_ALL_MULTICAST | AX_RX_MULTICAST;

    if(u->netdev->flags & IFF_PROMISC) control |= AX_RX_PROMISCUOUS;

    // Every group is accepted, so the hash has every bit set; axen sets the groups' bits, or none when it takes all.
    static const u8 hash[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

    mac_write(u, AX_MULTICAST_FILTER, hash, sizeof(hash));
    mac_write16(u, AX_RX_CONTROL, control);
}

static int ax88179_init(struct usbnet *u, u8 *mac)
{
    struct ax88179_state *s = usbnet_state(u, struct ax88179_state);

    memset(s, 0, sizeof(*s));
    s->flags = u->chip_flags;

    // The AX88179A and the AX88772D take the AX88179's identifiers; their release number tells them apart.
    u8 descriptor[18];

    if(dos64k_usb_control(u->usb, 0x80, 0x06, 0x0100, 0, descriptor, sizeof(descriptor)) == sizeof(descriptor))
        switch(usbnet_get16(descriptor + 12))
        {
            case 0x0200:
                s->flags = AX88179A;
                break;
            case 0x0300:
                s->flags = AX88772D;
                break;
        }
    else
        dev_warn(&u->dev, "no device descriptor: taken for an %s", chip_name(s->flags));

    // The address, which the chip has from its EEPROM, is read before anything else, as axen does.
    if(mac_read(u, AX_NODE_ID, mac, ETH_ALEN))
    {
        dev_err(&u->dev, "the chip gives no address");
        return -EIO;
    }

    int error = chip_setup(u, mac);

    if(error) return error;

    msleep(1);

    // What axen's axen_init() does after resetting the chip: this register, the filter, and the receiver.
    mac_write8(u, AX_UNKNOWN_28, 0x01);
    ax88179_set_rx_mode(u);

    u16 control = 0;

    if(mac_read16(u, AX_RX_CONTROL, &control) || mac_write16(u, AX_RX_CONTROL, control | AX_RX_START))
    {
        dev_err(&u->dev, "the receiver cannot be started");
        return -EIO;
    }

    // The PHY negotiates every speed it has, with pause frames; the AX88772D has no gigabit.
    phy_write(u, USBNET_MII_ADVERTISE, USBNET_ADVERTISE_ALL | USBNET_ADVERTISE_PAUSE);
    phy_write(u, USBNET_MII_CTRL1000, s->flags & AX88772D ? 0 : USBNET_ADVERTISE_1000FULL | USBNET_ADVERTISE_1000HALF);
    phy_write(u, USBNET_MII_BMCR, USBNET_BMCR_ANENABLE | USBNET_BMCR_ANRESTART);

    dev_info(&u->dev, "address %02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return 0;
}

/**
 * Takes the frames out of one bulk IN transfer. The chip puts them first, each behind 2 bytes of 0xEE and on an
 * 8-byte boundary; then a header of 4 bytes for each; then 4 bytes giving the headers' offset (high half) and their
 * count (low half). The AX88179's lengths count the frame's CRC too; the AX88179A's and the AX88772D's do not, and
 * they put an empty header after each frame's.
 */
static void ax88179_receive(struct usbnet *u, struct napi_struct *napi, const u8 *data, u32 length)
{
    struct ax88179_state *s = usbnet_state(u, struct ax88179_state);

    if(length < 4)
    {
        u->netdev->stats.rx_errors++;
        return;
    }

    u32 last    = usbnet_get32(data + length - 4);
    u32 headers = last >> 16;
    u32 count   = last & 0xFFFF;

    if(count > AX_RX_PACKETS_MAX || headers > length - 4 || count > (length - 4 - headers) / 4)
    {
        u->netdev->stats.rx_errors++;
        return;
    }

    // The 0xEE bytes ahead of the frame, and the AX88179's CRC after it.
    u32 padding = s->flags & (AX88179A | AX88772D) ? 2 : 2 + 4;
    u32 at      = 0;

    for(u32 i = 0; i < count; i++)
    {
        u32 header = usbnet_get32(data + headers + 4 * i);
        u32 size   = AX_RXHDR_LENGTH(header);

        // An empty header, which follows each frame's on the AX88179A.
        if(size == 0) continue;

        if(size < 2 || at + size > headers || data[at] != AX_RX_MAGIC || data[at + 1] != AX_RX_MAGIC)
        {
            u->netdev->stats.rx_errors += count - i;
            return;
        }

        if(header & (AX_RXHDR_CRC_ERROR | AX_RXHDR_DROP_ERROR))
        {
            u->netdev->stats.rx_errors++;

            if(header & AX_RXHDR_CRC_ERROR) u->netdev->stats.rx_crc_errors++;
        }
        else if(size <= padding)
            u->netdev->stats.rx_length_errors++;
        else
            usbnet_deliver(u, napi, data + at + 2, size - padding);

        // The next frame starts on an 8-byte boundary.
        at += (size + 7) & ~7U;
    }
}

/**
 * Puts a frame behind its 8-byte header: its length, and a word for segmentation offload, 0. A transfer that is a
 * whole number of packets is ended by an empty header whose second word asks for padding, as axen does. axen sets that
 * rule by 64, 512 or 4096 bytes, as it asks the host controller for a short packet after the transfer as well; here
 * the bulk OUT endpoint's packet size is used, since the common part sends no zero-length packet.
 */
static unsigned ax88179_wrap(struct usbnet *u, const u8 *frame, unsigned length)
{
    if(AX_TX_HEADER + length + AX_TX_HEADER > USBNET_TRANSFER) return 0;

    usbnet_put32(u->tx, length);
    usbnet_put32(u->tx + 4, 0);
    memcpy(u->tx + AX_TX_HEADER, frame, length);

    unsigned transfer = AX_TX_HEADER + length;

    if(u->out_max_packet && transfer % u->out_max_packet == 0)
    {
        usbnet_put32(u->tx + transfer, 0);
        usbnet_put32(u->tx + transfer + 4, AX_TX_PADDING);
        transfer += AX_TX_HEADER;
    }

    return transfer;
}

/**
 * Whether the link is up. When it comes up, or its speed or duplex changes, the medium mode is set for it, as axen's
 * axen_miibus_statchg() does; the AX88772D has no gigabit, and a gigabit link is not up for it.
 */
static bool ax88179_link(struct usbnet *u)
{
    struct ax88179_state *s = usbnet_state(u, struct ax88179_state);

    // The link status bit holds a loss until it is read: the second read tells the link now.
    phy_read(u, USBNET_MII_BMSR);

    int bmsr = phy_read(u, USBNET_MII_BMSR);
    int bmcr = phy_read(u, USBNET_MII_BMCR);

    if(bmsr < 0 || bmcr < 0 || !(bmsr & USBNET_BMSR_LSTATUS) ||
       ((bmcr & USBNET_BMCR_ANENABLE) && !(bmsr & MII_BMSR_ANEGCOMPLETE)))
    {
        if(s->link) dev_info(&u->dev, "link down");

        s->link = false;
        return false;
    }

    u16  speed       = 10;
    bool full_duplex = false;

    if(bmcr & USBNET_BMCR_ANENABLE)
    {
        int advertise = phy_read(u, USBNET_MII_ADVERTISE);
        int partner   = phy_read(u, USBNET_MII_LPA);
        int ctrl1000  = phy_read(u, USBNET_MII_CTRL1000);
        int stat1000  = phy_read(u, USBNET_MII_STAT1000);

        if(advertise < 0 || partner < 0 || ctrl1000 < 0 || stat1000 < 0) return s->link;

        int common = advertise & partner;

        if((ctrl1000 & USBNET_ADVERTISE_1000FULL) && (stat1000 & MII_STAT1000_FULL))
        {
            speed       = 1000;
            full_duplex = true;
        }
        else if((ctrl1000 & USBNET_ADVERTISE_1000HALF) && (stat1000 & MII_STAT1000_HALF))
            speed = 1000;
        else if(common & 0x0100)
        {
            speed       = 100;
            full_duplex = true;
        }
        else if(common & 0x0080)
            speed = 100;
        else if(common & 0x0040)
            full_duplex = true;
    }
    else
    {
        // A forced speed: bits 6 and 13 of the control register, and bit 8 for full duplex.
        speed       = bmcr & 0x0040 ? 1000 : bmcr & 0x2000 ? 100 : 10;
        full_duplex = bmcr & 0x0100;
    }

    if(speed == 1000 && (s->flags & AX88772D))
    {
        s->link = false;
        return false;
    }

    if(s->link && s->speed == speed && s->full_duplex == full_duplex) return true;

    u16 medium = AX_MEDIUM_RECEIVE | AX_MEDIUM_ALWAYS_ONE | AX_MEDIUM_RX_FLOW | AX_MEDIUM_TX_FLOW;

    if(full_duplex) medium |= AX_MEDIUM_FULL_DUPLEX;

    if(speed == 1000)
        medium |= AX_MEDIUM_GIGABIT | AX_MEDIUM_125MHZ;
    else if(speed == 100)
        medium |= AX_MEDIUM_100MBIT;

    if(mac_write16(u, AX_MEDIUM, medium))
    {
        // The link is taken for down, and the medium mode is tried again next second.
        dev_warn(&u->dev, "the medium mode cannot be set");
        s->link = false;
        return false;
    }

    s->link        = true;
    s->speed       = speed;
    s->full_duplex = full_duplex;
    dev_info(&u->dev, "link up at %u Mbit/s, %s duplex", speed, full_duplex ? "full" : "half");
    return true;
}

static int ax88179_set_address(struct usbnet *u, const u8 *mac) { return mac_write(u, AX_NODE_ID, mac, ETH_ALEN); }

static const struct usbnet_chip ax88179 = {
    .rx_size     = 16384,
    .init        = ax88179_init,
    .receive     = ax88179_receive,
    .wrap        = ax88179_wrap,
    .set_rx_mode = ax88179_set_rx_mode,
    .link        = ax88179_link,
    .set_address = ax88179_set_address,
};

/** axen's devices. axen leaves the AX88178A out, as untested; it is taken here, untested as well. */
static const struct usbnet_match devices[] = {
    {0x0B95, 0x178A, &ax88179, AX88178A, "ASIX AX88178A USB Gigabit Ethernet"},
    {0x0B95, 0x1790, &ax88179, AX88179, "ASIX AX88179 USB 3.0 Gigabit Ethernet"},
    {0x2001, 0x4A00, &ax88179, AX88179, "D-Link DUB-1312 USB 3.0 Gigabit Ethernet"},
    {0x17EF, 0x304B, &ax88179, AX88179, "Lenovo USB 3.0 Gigabit Ethernet (AX88179)"},
    {0x04E8, 0xA100, &ax88179, AX88179, "Samsung USB 3.0 Gigabit Ethernet (AX88179)"},
    {0x0DF6, 0x0072, &ax88179, AX88179, "Sitecom LN-032 USB 3.0 Gigabit Ethernet"},
    {0},
};

/// The chips' IDs go in the .SYS for INSTALLHW (D175).
DOS64_DRIVER_HWIDS(DOS64_HWIDS_USB_ID, devices);

const struct usbnet_module usbnet_module = {
    .chips   = devices,
    .waiting = "ASIX AX88179 and AX88178A USB Ethernet adapters",
};