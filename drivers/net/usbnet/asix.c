// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (C) 2003-2006 David Hollis <dhollis@davehollis.com>
 * Copyright (C) 2005 Phil Chang <pchang23@sbcglobal.net>
 * Copyright (C) 2006 James Painter <jamie.painter@iname.com>
 * Copyright (c) 2002-2003 TiVo Inc.
 * Copyright (C) 2012 OMICRON electronics GmbH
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
 * @file asix.c
 * @brief ASIX.SYS: ASIX's USB 2.0 Ethernet chips, the AX88172, AX88172A, AX88178 and AX88772 family.
 *
 * The chips are the AX88172 (10/100, bare frames), the AX88172A (10/100, an embedded or an external PHY), the AX88178
 * (10/100/1000 with an external PHY powered through its GPIOs) and the AX88772, AX88772A, AX88772B and AX88772C
 * (10/100, an embedded PHY), with their OEM clones. All but the AX88172 put a 4-byte header, the frame's length and its
 * complement, before each frame in both directions, and pack several frames in a bulk IN transfer of up to 2048 bytes.
 *
 * The code is DOS64's own, written from Linux's drivers/net/usb/asix_devices.c, asix_common.c, asix.h and ax88172a.c,
 * which are GPL-2.0-or-later: the register numbers, the reset sequences, the PHY and medium mode setups, the framing
 * and the device table come from them. OpenBSD's axe(4) carries a licence that is not compatible with the GPL, and was
 * not used. Linux learns of the link of the AX88172 and AX88178 from their interrupt endpoint, and drives the PHYs of
 * the others through phylib; here the PHY's own registers are read each second instead. Left out are the Linux
 * Automation 10Base-T1L adapter, whose PHY needs a driver of its own, jumbo frames, the multicast hash filter (every
 * multicast group is taken), Wake-on-LAN, the EEPROM's ethtool access and suspending. None of it has been tried on
 * hardware.
 */

#define DRV_NAME "asix"

#include "usbnet.h"

/** The chips' vendor requests. */
#define AX_CMD_SET_SW_MII         0x06
#define AX_CMD_READ_MII_REG       0x07
#define AX_CMD_WRITE_MII_REG      0x08
#define AX_CMD_STATMNGSTS_REG     0x09
#define AX_CMD_SET_HW_MII         0x0A
#define AX_CMD_READ_EEPROM        0x0B
#define AX_CMD_WRITE_ENABLE       0x0D
#define AX_CMD_WRITE_DISABLE      0x0E
#define AX_CMD_READ_RX_CTL        0x0F
#define AX_CMD_WRITE_RX_CTL       0x10
#define AX_CMD_WRITE_IPG0         0x12
#define AX_CMD_READ_NODE_ID       0x13
#define AX_CMD_WRITE_NODE_ID      0x14
#define AX88172_CMD_READ_NODE_ID  0x17
#define AX_CMD_READ_PHY_ID        0x19
#define AX_CMD_READ_MEDIUM_STATUS 0x1A
#define AX_CMD_WRITE_MEDIUM_MODE  0x1B
#define AX_CMD_READ_GPIOS         0x1E
#define AX_CMD_WRITE_GPIOS        0x1F
#define AX_CMD_SW_RESET           0x20
#define AX_CMD_SW_PHY_STATUS      0x21
#define AX_CMD_SW_PHY_SELECT      0x22
#define AX_QCTCTRL                0x2A

/** The AX88772's chip code, in its STATMNGSTS register, and the bit saying the host may reach the MII. */
#define AX_CHIPCODE_MASK     0x70
#define AX_AX88772_CHIPCODE  0x00
#define AX_AX88772A_CHIPCODE 0x10
#define AX_AX88772B_CHIPCODE 0x20
#define AX_HOST_EN           0x01

#define AX_PHYSEL_SSEN         0x10
#define AX_PHY_SELECT_MASK     0x0C
#define AX_PHY_SELECT_INTERNAL 0x00
#define AX_PHY_SELECT_EXTERNAL 0x04
#define AX_EMBD_PHY_ADDR       0x10

#define AX_SWRESET_CLEAR 0x00
#define AX_SWRESET_PRL   0x08
#define AX_SWRESET_IPRL  0x20
#define AX_SWRESET_IPPD  0x40

#define AX88772_IPG0_DEFAULT 0x15
#define AX88772_IPG1_DEFAULT 0x0C
#define AX88772_IPG2_DEFAULT 0x12

/** The AX88172's medium mode register. */
#define AX88172_MEDIUM_FD      0x02
#define AX88172_MEDIUM_TX      0x04
#define AX88172_MEDIUM_FC      0x10
#define AX88172_MEDIUM_DEFAULT (AX88172_MEDIUM_FD | AX88172_MEDIUM_TX | AX88172_MEDIUM_FC)

/** The medium mode register of the others. */
#define AX_MEDIUM_PF   0x0080
#define AX_MEDIUM_JFE  0x0040
#define AX_MEDIUM_TFC  0x0020
#define AX_MEDIUM_RFC  0x0010
#define AX_MEDIUM_ENCK 0x0008
#define AX_MEDIUM_AC   0x0004
#define AX_MEDIUM_FD   0x0002
#define AX_MEDIUM_GM   0x0001
#define AX_MEDIUM_PS   0x0200
#define AX_MEDIUM_RE   0x0100

#define AX88178_MEDIUM_DEFAULT \
    (AX_MEDIUM_PS | AX_MEDIUM_FD | AX_MEDIUM_AC | AX_MEDIUM_RFC | AX_MEDIUM_TFC | AX_MEDIUM_JFE | AX_MEDIUM_RE)
#define AX88772_MEDIUM_DEFAULT (AX_MEDIUM_FD | AX_MEDIUM_PS | AX_MEDIUM_AC | AX_MEDIUM_RE)

/** The receive control register of all but the AX88172: the 2048-byte bursts are MFB 0. */
#define AX_RX_CTL_SO       0x0080
#define AX_RX_CTL_AB       0x0008
#define AX_RX_CTL_AMALL    0x0002
#define AX_RX_CTL_PRO      0x0001
#define AX_RX_CTL_MFB_2048 0x0000
#define AX_DEFAULT_RX_CTL  (AX_RX_CTL_SO | AX_RX_CTL_AB | AX_RX_CTL_MFB_2048)

/** The AX88172's receive control register. */
#define AX88172_RX_CTL_BASE  0x8C
#define AX88172_RX_CTL_AMALL 0x02
#define AX88172_RX_CTL_PRO   0x01

#define AX_GPIO_GPO1EN 0x04
#define AX_GPIO_GPO_1  0x08
#define AX_GPIO_GPO2EN 0x10
#define AX_GPIO_GPO_2  0x20
#define AX_GPIO_RSE    0x80

/** The AX88772A's embedded PHY's own registers, and what they hold after a good reset. */
#define AX88772A_PHY14H         0x14
#define AX88772A_PHY14H_DEFAULT 0x442C
#define AX88772A_PHY15H         0x15
#define AX88772A_PHY15H_DEFAULT 0x03C8
#define AX88772A_PHY16H         0x16
#define AX88772A_PHY16H_DEFAULT 0x4044

/** The AX88178's external PHYs: the EEPROM's word 0x17 says which, and how its LEDs go. */
#define PHY_MODE_MARVELL     0x00
#define PHY_MODE_RTL8211CL   0x0C
#define MII_MARVELL_CTRL     0x14
#define MII_MARVELL_LED_CTRL 0x18
#define MARVELL_LED_MANUAL   0x19
#define MII_MARVELL_STATUS   0x1B
#define MARVELL_CTRL_TXDELAY 0x0002
#define MARVELL_CTRL_RXDELAY 0x0080

/** MII bits that usbnet.h does not have. */
#define MII_PHYSID1         0x02
#define MII_PHYSID2         0x03
#define BMCR_SPEED1000      0x0040
#define BMCR_FULLDPLX       0x0100
#define BMCR_PDOWN          0x0800
#define BMCR_SPEED100       0x2000
#define ADVERTISE_PAUSE_CAP 0x0400
#define LPA_10FULL          0x0040
#define LPA_100HALF         0x0080
#define LPA_100FULL         0x0100
#define LPA_PAUSE_CAP       0x0400
#define LPA_1000HALF        0x0400
#define LPA_1000FULL        0x0800

/** The largest frame the chips' headers may announce: a VLAN-tagged frame of the standard MTU. */
#define AX_MAX_FRAME (ETH_FRAME_LEN + VLAN_HLEN)

/** What a device table entry's flags say: the model, how to read the address, and the AX88172's GPIO toggles. */
#define ASIX_MODEL_MASK  0x0F000000u
#define ASIX_AX88172     0x01000000u
#define ASIX_AX88172A    0x02000000u
#define ASIX_AX88178     0x03000000u
#define ASIX_AX88772     0x04000000u
#define ASIX_EEPROM_MAC  0x10000000u  ///< The address is in the EEPROM's words 4 to 6.
#define ASIX_NO_PHY_INIT 0x20000000u  ///< An AX88178 without the GPIO and PHY setup: the FiberGecko's SFP.
#define ASIX_GPIO_MASK   0x00FFFFFFu  ///< The AX88172's three GPIO values, written from the highest byte down.

/** The chip's own state, in u->chip_state. */
struct asix_state
{
    u32  model;
    u32  header;            ///< A frame header, while its two halves are split between transfers.
    u16  remaining;         ///< Bytes of a frame that started in an earlier transfer, which are skipped.
    u16  medium;            ///< The medium mode last written when the link changed.
    u8   phy;               ///< The PHY's MII address.
    u8   chipcode;          ///< The AX88772's chip code.
    u8   phymode, ledmode;  ///< The AX88178's PHY and LED modes, from its EEPROM.
    bool embedded;          ///< The PHY in the chip, rather than an external one.
    bool split_head;        ///< The first half of a frame header ended the last transfer.
    bool link;              ///< The link was up at the last look.
    bool gigabit;           ///< The PHY knows 1000 Mbit/s.
};

static struct asix_state *state(struct usbnet *u) { return usbnet_state(u, struct asix_state); }

/** A vendor request bringing exactly @p size bytes: 0, or a negative error. */
static int ax_read(struct usbnet *u, u8 cmd, u16 value, u16 index, void *data, u16 size)
{
    int ret = usbnet_read(u, cmd, value, index, data, size);

    if(ret < (int)size)
    {
        dev_warn(&u->dev, "request %02x (value %04x, index %04x) brings %d bytes of %u", cmd, value, index, ret, size);
        return ret < 0 ? ret : -EIO;
    }

    return 0;
}

/** A vendor request giving the chip a value, and maybe data: 0, or a negative error. */
static int ax_write(struct usbnet *u, u8 cmd, u16 value, u16 index, const void *data, u16 size)
{
    int ret = usbnet_write(u, cmd, value, index, data, size);

    if(ret < 0)
    {
        dev_warn(&u->dev, "request %02x (value %04x, index %04x) fails: %d", cmd, value, index, ret);
        return ret;
    }

    return 0;
}

static int ax_sw_reset(struct usbnet *u, u8 flags) { return ax_write(u, AX_CMD_SW_RESET, flags, 0, NULL, 0); }

static int ax_write_rx_ctl(struct usbnet *u, u16 mode) { return ax_write(u, AX_CMD_WRITE_RX_CTL, mode, 0, NULL, 0); }

static int ax_write_medium(struct usbnet *u, u16 mode)
{ return ax_write(u, AX_CMD_WRITE_MEDIUM_MODE, mode, 0, NULL, 0); }

static int ax_write_gpio(struct usbnet *u, u16 value, unsigned sleep)
{
    int ret = ax_write(u, AX_CMD_WRITE_GPIOS, value, 0, NULL, 0);

    if(sleep) msleep(sleep);

    return ret;
}

static u16 ax_read_rx_ctl(struct usbnet *u)
{
    u8 v[2] = {0};

    ax_read(u, AX_CMD_READ_RX_CTL, 0, 0, v, 2);
    return usbnet_get16(v);
}

static u16 ax_read_medium_status(struct usbnet *u)
{
    u8 v[2] = {0};

    ax_read(u, AX_CMD_READ_MEDIUM_STATUS, 0, 0, v, 2);
    return usbnet_get16(v);
}

/** Takes the MII from the chip's hardware, waiting until the chip says the host has it: 0, or a negative error. */
static int ax_take_mii(struct usbnet *u)
{
    int ret = -ETIMEDOUT;

    for(int i = 0; i < 30; i++)
    {
        u8 smsr;

        ret = ax_write(u, AX_CMD_SET_SW_MII, 0, 0, NULL, 0);

        if(ret < 0) return ret;

        usleep_range(1000, 1100);
        ret = ax_read(u, AX_CMD_STATMNGSTS_REG, 0, 0, &smsr, 1);

        if(ret == 0 && (smsr & AX_HOST_EN)) return 0;
    }

    return -ETIMEDOUT;
}

/** PHY register @p reg: its value, or a negative error. The MII goes back to the hardware after it. */
static int mdio_read(struct usbnet *u, u8 reg)
{
    u8  v[2];
    int ret = ax_take_mii(u);

    if(ret < 0) return ret;

    ret = ax_read(u, AX_CMD_READ_MII_REG, state(u)->phy, reg, v, 2);

    int hw = ax_write(u, AX_CMD_SET_HW_MII, 0, 0, NULL, 0);

    if(ret < 0) return ret;
    if(hw < 0) return hw;

    return usbnet_get16(v);
}

static int mdio_write(struct usbnet *u, u8 reg, u16 value)
{
    u8  v[2];
    int ret = ax_take_mii(u);

    if(ret < 0) return ret;

    usbnet_put16(v, value);
    ret = ax_write(u, AX_CMD_WRITE_MII_REG, state(u)->phy, reg, v, 2);

    int hw = ax_write(u, AX_CMD_SET_HW_MII, 0, 0, NULL, 0);

    return ret < 0 ? ret : hw;
}

/** Resets the PHY with BMCR bits @p bits, and waits for the reset to end, as IEEE 802.3 22.2.4.1.1 allows 500 ms. */
static void phy_reset(struct usbnet *u, u16 bits)
{
    mdio_write(u, USBNET_MII_BMCR, bits);
    udelay(500);

    for(int i = 0; i < 5000; i++)
    {
        int bmcr = mdio_read(u, USBNET_MII_BMCR);

        if(bmcr >= 0 && !(bmcr & USBNET_BMCR_RESET)) return;

        udelay(100);
    }

    dev_err(&u->dev, "the PHY at %u does not end its reset", state(u)->phy);
}

/** Restarts auto-negotiation, when it is on. */
static void phy_restart_aneg(struct usbnet *u)
{
    int bmcr = mdio_read(u, USBNET_MII_BMCR);

    if(bmcr >= 0 && (bmcr & USBNET_BMCR_ANENABLE)) mdio_write(u, USBNET_MII_BMCR, (u16)(bmcr | USBNET_BMCR_ANRESTART));
}

/** The PHY's identifier, from its PHYSID registers, waited for as the PHY may not be ready yet; 0 when unknown. */
static u32 phy_id(struct usbnet *u)
{
    int reg = 0;

    for(int i = 0; i < 100; i++)
    {
        reg = mdio_read(u, MII_PHYSID1);

        if(reg < 0) return 0;
        if(reg != 0 && reg != 0xFFFF) break;

        mdelay(1);
    }

    if(reg <= 0 || reg == 0xFFFF) return 0;

    int low = mdio_read(u, MII_PHYSID2);

    return low < 0 ? 0 : (u32)reg << 16 | (u32)low;
}

/** The PHY's address, as the chip says: its embedded PHY's when @p internal, else the external one's. */
static int read_phy_addr(struct usbnet *u, bool internal)
{
    u8  buf[2];
    int ret = ax_read(u, AX_CMD_READ_PHY_ID, 0, 0, buf, 2);

    if(ret < 0)
    {
        dev_err(&u->dev, "the chip gives no PHY address: %d", ret);
        return ret;
    }

    if(buf[internal ? 1 : 0] >= 32)
    {
        dev_err(&u->dev, "invalid PHY address %u", buf[internal ? 1 : 0]);
        return -ENODEV;
    }

    return buf[internal ? 1 : 0];
}

/** Writes the address the chip takes frames for: the one read from it, or a random one when that is not valid. */
static int write_node_id(struct usbnet *u, u8 *mac)
{
    if(!is_valid_ether_addr(mac))
    {
        dev_warn(&u->dev, "the chip has no valid address: a random address is used");
        eth_random_addr(mac);
    }

    return ax_write(u, AX_CMD_WRITE_NODE_ID, 0, 0, mac, ETH_ALEN);
}

static void asix_set_rx_mode(struct usbnet *u)
{
    bool promiscuous = u->netdev->flags & IFF_PROMISC;

    if(state(u)->model == ASIX_AX88172)
        ax_write_rx_ctl(u, AX88172_RX_CTL_BASE | (promiscuous ? AX88172_RX_CTL_PRO : AX88172_RX_CTL_AMALL));
    else
        ax_write_rx_ctl(u, AX_DEFAULT_RX_CTL | (promiscuous ? AX_RX_CTL_PRO : AX_RX_CTL_AMALL));
}

/** The AX88172: its GPIOs toggled as its maker wants, its address, its PHY reset and negotiating. */
static int ax88172_init(struct usbnet *u, u8 *mac)
{
    struct asix_state *s    = state(u);
    u32                gpio = u->chip_flags & ASIX_GPIO_MASK;
    int                ret;

    for(int i = 2; i >= 0; i--)
    {
        ret = ax_write(u, AX_CMD_WRITE_GPIOS, (gpio >> (i * 8)) & 0xFF, 0, NULL, 0);

        if(ret < 0) return ret;

        msleep(5);
    }

    ret = ax_write_rx_ctl(u, 0x80);

    if(ret < 0) return ret;

    ret = ax_read(u, AX88172_CMD_READ_NODE_ID, 0, 0, mac, ETH_ALEN);

    if(ret < 0)
    {
        dev_err(&u->dev, "the chip gives no address");
        return ret;
    }

    ret = read_phy_addr(u, true);

    if(ret < 0) return ret;

    s->phy = (u8)ret;
    dev_info(&u->dev, "ASIX AX88172, GPIOs %06x, PHY at %u", (unsigned)gpio, s->phy);

    phy_reset(u, USBNET_BMCR_RESET);
    mdio_write(u, USBNET_MII_ADVERTISE, USBNET_ADVERTISE_ALL | ADVERTISE_PAUSE_CAP);
    phy_restart_aneg(u);

    ret = ax_write_medium(u, AX88172_MEDIUM_DEFAULT);

    if(ret < 0) return ret;

    asix_set_rx_mode(u);
    return 0;
}

/** The first AX88772's reset: the embedded PHY or an external one selected and reset, the IPG and the address. */
static int ax88772_hw_reset(struct usbnet *u, u8 *mac)
{
    struct asix_state *s = state(u);
    int                ret;

    ret = ax_write_gpio(u, AX_GPIO_RSE | AX_GPIO_GPO_2 | AX_GPIO_GPO2EN, 5);

    if(ret < 0) return ret;

    ret = ax_write(u, AX_CMD_SW_PHY_SELECT, s->embedded, 0, NULL, 0);

    if(ret < 0) return ret;

    if(s->embedded)
    {
        if((ret = ax_sw_reset(u, AX_SWRESET_IPPD)) < 0) return ret;

        usleep_range(10000, 11000);

        if((ret = ax_sw_reset(u, AX_SWRESET_CLEAR)) < 0) return ret;

        msleep(60);

        if((ret = ax_sw_reset(u, AX_SWRESET_IPRL | AX_SWRESET_PRL)) < 0) return ret;
    }
    else if((ret = ax_sw_reset(u, AX_SWRESET_IPPD | AX_SWRESET_PRL)) < 0)
        return ret;

    msleep(150);

    if((ret = ax_write_rx_ctl(u, AX_DEFAULT_RX_CTL)) < 0) return ret;
    if((ret = ax_write_medium(u, AX88772_MEDIUM_DEFAULT)) < 0) return ret;

    ret = ax_write(u, AX_CMD_WRITE_IPG0, AX88772_IPG0_DEFAULT | AX88772_IPG1_DEFAULT, AX88772_IPG2_DEFAULT, NULL, 0);

    if(ret < 0) return ret;
    if((ret = write_node_id(u, mac)) < 0) return ret;

    return ax_write_rx_ctl(u, AX_DEFAULT_RX_CTL);
}

/** The AX88772A, AX88772B and AX88772C's reset, which differs from the first one's in its PHY's handling. */
static int ax88772a_hw_reset(struct usbnet *u, u8 *mac)
{
    struct asix_state *s = state(u);
    int                ret;

    if((ret = ax_write_gpio(u, AX_GPIO_RSE, 5)) < 0) return ret;

    ret = ax_write(u, AX_CMD_SW_PHY_SELECT, s->embedded | AX_PHYSEL_SSEN, 0, NULL, 0);

    if(ret < 0) return ret;

    usleep_range(10000, 11000);

    if((ret = ax_sw_reset(u, AX_SWRESET_IPPD | AX_SWRESET_IPRL)) < 0) return ret;

    usleep_range(10000, 11000);

    if((ret = ax_sw_reset(u, AX_SWRESET_IPRL)) < 0) return ret;

    msleep(160);

    if((ret = ax_sw_reset(u, AX_SWRESET_CLEAR)) < 0) return ret;
    if((ret = ax_sw_reset(u, AX_SWRESET_IPRL)) < 0) return ret;

    msleep(200);

    if(s->chipcode == AX_AX88772B_CHIPCODE)
    {
        if((ret = ax_write(u, AX_QCTCTRL, 0x8000, 0x8001, NULL, 0)) < 0) return ret;
    }
    else if(s->chipcode == AX_AX88772A_CHIPCODE)
    {
        // The PHY's registers 0x14 to 0x16 are given their defaults back when they lost them.
        static const u16 defaults[3][2] = {
            {AX88772A_PHY14H, AX88772A_PHY14H_DEFAULT},
            {AX88772A_PHY15H, AX88772A_PHY15H_DEFAULT},
            {AX88772A_PHY16H, AX88772A_PHY16H_DEFAULT}
        };

        for(int i = 0; i < 3; i++)
            if(mdio_read(u, (u8)defaults[i][0]) != defaults[i][1]) mdio_write(u, (u8)defaults[i][0], defaults[i][1]);
    }

    ret = ax_write(u, AX_CMD_WRITE_IPG0, AX88772_IPG0_DEFAULT | AX88772_IPG1_DEFAULT, AX88772_IPG2_DEFAULT, NULL, 0);

    if(ret < 0) return ret;
    if((ret = write_node_id(u, mac)) < 0) return ret;
    if((ret = ax_write_rx_ctl(u, AX_DEFAULT_RX_CTL)) < 0) return ret;
    if((ret = ax_write_medium(u, AX88772_MEDIUM_DEFAULT)) < 0) return ret;

    return ax_write_rx_ctl(u, AX_DEFAULT_RX_CTL);
}

/** The AX88772 family: the address, the chip code saying which reset, and the PHY negotiating 10 and 100 Mbit/s. */
static int ax88772_init(struct usbnet *u, u8 *mac)
{
    struct asix_state *s   = state(u);
    int                ret = 0;

    if(u->chip_flags & ASIX_EEPROM_MAC)
    {
        for(int i = 0; i < ETH_ALEN / 2; i++)
            if((ret = ax_read(u, AX_CMD_READ_EEPROM, 0x04 + i, 0, mac + i * 2, 2)) < 0) break;
    }
    else
        ret = ax_read(u, AX_CMD_READ_NODE_ID, 0, 0, mac, ETH_ALEN);

    if(ret < 0)
    {
        dev_err(&u->dev, "the chip gives no address");
        return ret;
    }

    ret = read_phy_addr(u, true);

    if(ret < 0) return ret;

    s->phy      = (u8)ret;
    s->embedded = (s->phy & 0x1F) == AX_EMBD_PHY_ADDR;

    u8 smsr;

    if((ret = ax_read(u, AX_CMD_STATMNGSTS_REG, 0, 0, &smsr, 1)) < 0) return ret;

    s->chipcode = smsr & AX_CHIPCODE_MASK;
    dev_info(&u->dev, "ASIX %s (chip code %02x), %s PHY at %u",
             s->chipcode == AX_AX88772_CHIPCODE    ? "AX88772"
             : s->chipcode == AX_AX88772A_CHIPCODE ? "AX88772A"
             : s->chipcode == AX_AX88772B_CHIPCODE ? "AX88772B"
                                                   : "AX88772C or later",
             s->chipcode, s->embedded ? "embedded" : "external", s->phy);

    ret = s->chipcode == AX_AX88772_CHIPCODE ? ax88772_hw_reset(u, mac) : ax88772a_hw_reset(u, mac);

    if(ret < 0)
    {
        dev_err(&u->dev, "the chip does not reset: %d", ret);
        return ret;
    }

    dev_info(&u->dev, "RX_CTL %04x, medium status %04x after the reset", ax_read_rx_ctl(u), ax_read_medium_status(u));

    // Linux's phylib starts the PHY now: reset, 10 and 100 Mbit/s with symmetric pause, auto-negotiation.
    phy_reset(u, USBNET_BMCR_RESET | USBNET_BMCR_ANENABLE);
    mdio_write(u, USBNET_MII_ADVERTISE, USBNET_ADVERTISE_ALL | ADVERTISE_PAUSE_CAP);
    phy_restart_aneg(u);

    asix_set_rx_mode(u);
    return 0;
}

/** Resets the AX88172A's PHY: the embedded one, or an external one with the embedded one powered down. */
static int ax88172a_reset_phy(struct usbnet *u)
{
    int ret;

    if((ret = ax_sw_reset(u, AX_SWRESET_IPPD)) < 0) return ret;

    msleep(150);

    if((ret = ax_sw_reset(u, AX_SWRESET_CLEAR)) < 0) return ret;

    msleep(150);
    return ax_sw_reset(u, state(u)->embedded ? AX_SWRESET_IPRL : AX_SWRESET_IPPD);
}

/** The AX88172A: its address, which PHY its EEPROM chose, that PHY reset, and the receiver set as the AX88772's. */
static int ax88172a_init(struct usbnet *u, u8 *mac)
{
    struct asix_state *s = state(u);
    u8                 status;
    int                ret;

    if((ret = ax_read(u, AX_CMD_READ_NODE_ID, 0, 0, mac, ETH_ALEN)) < 0)
    {
        dev_err(&u->dev, "the chip gives no address");
        return ret;
    }

    if((ret = ax_read(u, AX_CMD_SW_PHY_STATUS, 0, 0, &status, 1)) < 0) return ret;

    switch(status & AX_PHY_SELECT_MASK)
    {
        case AX_PHY_SELECT_INTERNAL:
            s->embedded = true;
            break;
        case AX_PHY_SELECT_EXTERNAL:
            s->embedded = false;
            break;
        default:
            dev_err(&u->dev, "the chip's PHY interface (%02x) is not supported", status);
            return -EOPNOTSUPP;
    }

    if((ret = read_phy_addr(u, s->embedded)) < 0) return ret;

    s->phy = (u8)ret;
    dev_info(&u->dev, "ASIX AX88172A, %s PHY at %u", s->embedded ? "embedded" : "external", s->phy);

    ax88172a_reset_phy(u);

    // Linux resets the PHY again when the interface opens.
    ax88172a_reset_phy(u);
    msleep(150);

    if((ret = ax_write_rx_ctl(u, 0)) < 0) return ret;

    msleep(150);
    ret = ax_write(u, AX_CMD_WRITE_IPG0, AX88772_IPG0_DEFAULT | AX88772_IPG1_DEFAULT, AX88772_IPG2_DEFAULT, NULL, 0);

    if(ret < 0) return ret;
    if((ret = write_node_id(u, mac)) < 0) return ret;
    if((ret = ax_write_rx_ctl(u, AX_DEFAULT_RX_CTL)) < 0) return ret;

    // The chip powers its PHY down when it powers up: the PHY is woken and negotiates as phylib's generic PHY does.
    int bmcr = mdio_read(u, USBNET_MII_BMCR);

    if(bmcr >= 0 && (bmcr & BMCR_PDOWN)) mdio_write(u, USBNET_MII_BMCR, (u16)(bmcr & ~BMCR_PDOWN));

    mdio_write(u, USBNET_MII_ADVERTISE, USBNET_ADVERTISE_ALL);
    bmcr = mdio_read(u, USBNET_MII_BMCR);

    if(bmcr >= 0)
        mdio_write(u, USBNET_MII_BMCR, (u16)((bmcr & ~BMCR_PDOWN) | USBNET_BMCR_ANENABLE | USBNET_BMCR_ANRESTART));

    asix_set_rx_mode(u);
    return 0;
}

/** Sets up a Marvell PHY on an AX88178: its RGMII delays, and its LEDs when the EEPROM asks. */
static void marvell_phy_init(struct usbnet *u)
{
    dev_dbg(&u->dev, "Marvell PHY status %04x", mdio_read(u, MII_MARVELL_STATUS));
    mdio_write(u, MII_MARVELL_CTRL, MARVELL_CTRL_RXDELAY | MARVELL_CTRL_TXDELAY);

    if(state(u)->ledmode)
    {
        int reg = mdio_read(u, MII_MARVELL_LED_CTRL);

        if(reg >= 0) mdio_write(u, MII_MARVELL_LED_CTRL, (u16)((reg & 0xF8FF) | (1 + 0x0100)));
    }
}

/** Sets up a Realtek RTL8211CL PHY on an AX88178, through its register pages. */
static void rtl8211cl_phy_init(struct usbnet *u)
{
    mdio_write(u, 0x1F, 0x0005);
    mdio_write(u, 0x0C, 0);

    int reg = mdio_read(u, 0x01);

    mdio_write(u, 0x01, (u16)((reg < 0 ? 0 : reg) | 0x0080));
    mdio_write(u, 0x1F, 0);

    if(state(u)->ledmode == 12)
    {
        mdio_write(u, 0x1F, 0x0002);
        mdio_write(u, 0x1A, 0x00CB);
        mdio_write(u, 0x1F, 0);
    }
}

/** Shows the link's speed on a Marvell PHY's LEDs. */
static void marvell_led_status(struct usbnet *u, unsigned speed)
{
    int reg = mdio_read(u, MARVELL_LED_MANUAL);

    if(reg < 0) return;

    reg &= 0xFC0F;
    reg |= speed == 1000 ? 0x03E0 : speed == 100 ? 0x03B0 : 0x02F0;
    mdio_write(u, MARVELL_LED_MANUAL, (u16)reg);
}

/** The AX88178's external PHY: powered up through the GPIOs its EEPROM says, selected, reset and negotiating. */
static int ax88178_phy_init(struct usbnet *u, u8 *mac)
{
    struct asix_state *s = state(u);
    u8                 status, word[2];
    int                ret;

    if((ret = ax_read(u, AX_CMD_READ_GPIOS, 0, 0, &status, 1)) < 0) return ret;

    dev_dbg(&u->dev, "GPIO status %02x", status);

    ax_write(u, AX_CMD_WRITE_ENABLE, 0, 0, NULL, 0);
    ret = ax_read(u, AX_CMD_READ_EEPROM, 0x0017, 0, word, 2);
    ax_write(u, AX_CMD_WRITE_DISABLE, 0, 0, NULL, 0);

    if(ret < 0)
    {
        dev_err(&u->dev, "the chip's EEPROM cannot be read");
        return ret;
    }

    u16 eeprom = usbnet_get16(word);

    if(eeprom == 0xFFFF)
    {
        s->phymode = PHY_MODE_MARVELL;
        s->ledmode = 0;
    }
    else
    {
        s->phymode = eeprom & 0x7F;
        s->ledmode = (u8)(eeprom >> 8);
    }

    // The external gigabit PHY is powered up through GPIO 1, then reset through GPIO 2 unless the LED mode is 1.
    ax_write_gpio(u, AX_GPIO_RSE | AX_GPIO_GPO_1 | AX_GPIO_GPO1EN, 40);

    if(eeprom >> 8 != 1)
    {
        ax_write_gpio(u, 0x003C, 30);
        ax_write_gpio(u, 0x001C, 300);
        ax_write_gpio(u, 0x003C, 30);
    }
    else
    {
        ax_write_gpio(u, AX_GPIO_GPO1EN, 30);
        ax_write_gpio(u, AX_GPIO_GPO1EN | AX_GPIO_GPO_1, 30);
    }

    u32 id = phy_id(u);

    dev_info(&u->dev, "external PHY %08x at %u, PHY mode %02x, LED mode %u", (unsigned)id, s->phy, s->phymode,
             s->ledmode);

    // The MII, GMII or RGMII interface to the external PHY is selected.
    ax_write(u, AX_CMD_SW_PHY_SELECT, 0, 0, NULL, 0);
    ax_sw_reset(u, 0);
    msleep(150);
    ax_sw_reset(u, AX_SWRESET_PRL | AX_SWRESET_IPPD);
    msleep(150);
    ax_write_rx_ctl(u, 0);

    if(s->phymode == PHY_MODE_MARVELL)
    {
        marvell_phy_init(u);
        msleep(60);
    }
    else if(s->phymode == PHY_MODE_RTL8211CL)
        rtl8211cl_phy_init(u);

    phy_reset(u, USBNET_BMCR_RESET | USBNET_BMCR_ANENABLE);
    mdio_write(u, USBNET_MII_ADVERTISE, USBNET_ADVERTISE_ALL | ADVERTISE_PAUSE_CAP);
    mdio_write(u, USBNET_MII_CTRL1000, USBNET_ADVERTISE_1000FULL);
    ax_write_medium(u, AX88178_MEDIUM_DEFAULT);
    phy_restart_aneg(u);

    if((ret = write_node_id(u, mac)) < 0) return ret;

    return ax_write_rx_ctl(u, AX_DEFAULT_RX_CTL);
}

/** The AX88178: its address and PHY address, its LEDs blinked by two resets, then its external PHY's setup. */
static int ax88178_init(struct usbnet *u, u8 *mac)
{
    struct asix_state *s = state(u);
    int                ret;

    if((ret = ax_read(u, AX_CMD_READ_NODE_ID, 0, 0, mac, ETH_ALEN)) < 0)
    {
        dev_err(&u->dev, "the chip gives no address");
        return ret;
    }

    if((ret = read_phy_addr(u, true)) < 0) return ret;

    s->phy     = (u8)ret;
    s->gigabit = true;
    dev_info(&u->dev, "ASIX AX88178%s, PHY at %u", u->chip_flags & ASIX_NO_PHY_INIT ? " with an SFP cage" : "", s->phy);

    ax_sw_reset(u, 0);
    msleep(150);
    ax_sw_reset(u, AX_SWRESET_PRL | AX_SWRESET_IPPD);
    msleep(150);

    if(u->chip_flags & ASIX_NO_PHY_INIT)
    {
        // Linux sets nothing more up on the FiberGecko: its medium mode follows the link, and its address stays.
        if(!is_valid_ether_addr(mac)) write_node_id(u, mac);

        ax_write_medium(u, AX88178_MEDIUM_DEFAULT | AX_MEDIUM_ENCK);
    }
    else if((ret = ax88178_phy_init(u, mac)) < 0)
    {
        dev_err(&u->dev, "the chip does not reset: %d", ret);
        return ret;
    }

    asix_set_rx_mode(u);
    return 0;
}

static int asix_init(struct usbnet *u, u8 *mac)
{
    struct asix_state *s = state(u);

    memset(s, 0, sizeof(*s));
    s->model = u->chip_flags & ASIX_MODEL_MASK;

    switch(s->model)
    {
        case ASIX_AX88172:
            return ax88172_init(u, mac);
        case ASIX_AX88172A:
            return ax88172a_init(u, mac);
        case ASIX_AX88178:
            return ax88178_init(u, mac);
        default:
            return ax88772_init(u, mac);
    }
}

/** What the PHY negotiated: whether the link is up, and its speed, duplex and pause. */
struct phy_link
{
    bool     up, full, pause;
    unsigned speed;
};

static struct phy_link read_phy_link(struct usbnet *u)
{
    struct phy_link l = {0};

    // The link status bit latches a failure: the second reading is the present state.
    mdio_read(u, USBNET_MII_BMSR);

    int bmsr = mdio_read(u, USBNET_MII_BMSR);

    if(bmsr < 0 || !(bmsr & USBNET_BMSR_LSTATUS)) return l;

    int bmcr = mdio_read(u, USBNET_MII_BMCR);

    if(bmcr < 0) return l;

    l.up = true;

    if(!(bmcr & USBNET_BMCR_ANENABLE))
    {
        l.full  = bmcr & BMCR_FULLDPLX;
        l.speed = state(u)->gigabit && (bmcr & BMCR_SPEED1000) ? 1000 : bmcr & BMCR_SPEED100 ? 100 : 10;
        return l;
    }

    int advertise = mdio_read(u, USBNET_MII_ADVERTISE), lpa = mdio_read(u, USBNET_MII_LPA);

    if(advertise < 0 || lpa < 0) return l;

    int common = advertise & lpa;

    l.pause = (advertise & ADVERTISE_PAUSE_CAP) && (lpa & LPA_PAUSE_CAP);

    if(state(u)->gigabit)
    {
        int ctrl1000 = mdio_read(u, USBNET_MII_CTRL1000), stat1000 = mdio_read(u, USBNET_MII_STAT1000);

        if(ctrl1000 >= 0 && stat1000 >= 0)
        {
            if((ctrl1000 & USBNET_ADVERTISE_1000FULL) && (stat1000 & LPA_1000FULL))
            {
                l.speed = 1000;
                l.full  = true;
                return l;
            }

            if((ctrl1000 & USBNET_ADVERTISE_1000HALF) && (stat1000 & LPA_1000HALF))
            {
                l.speed = 1000;
                return l;
            }
        }
    }

    if(common & LPA_100FULL)
    {
        l.speed = 100;
        l.full  = true;
    }
    else if(common & LPA_100HALF)
        l.speed = 100;
    else
    {
        l.speed = 10;
        l.full  = common & LPA_10FULL;
    }

    return l;
}

/** The medium mode for a link that came up, as Linux sets it for each chip. */
static u16 medium_mode(struct usbnet *u, const struct phy_link *l)
{
    u16 mode;

    switch(state(u)->model)
    {
        case ASIX_AX88172:
            // Linux writes |= ~FD here, which sets every bit of the byte: the half duplex it means is written.
            mode = AX88172_MEDIUM_DEFAULT;

            if(!l->full) mode &= (u16)~AX88172_MEDIUM_FD;

            return mode;
        case ASIX_AX88172A:
            mode = AX88772_MEDIUM_DEFAULT;

            if(!l->full) mode &= (u16)~AX_MEDIUM_FD;
            if(l->speed != 100) mode &= (u16)~AX_MEDIUM_PS;

            return mode;
        case ASIX_AX88178:
            mode = AX88178_MEDIUM_DEFAULT;

            if(l->speed == 1000)
                mode |= AX_MEDIUM_GM;
            else if(l->speed == 100)
                mode |= AX_MEDIUM_PS;
            else
                mode &= (u16) ~(AX_MEDIUM_PS | AX_MEDIUM_GM);

            mode |= AX_MEDIUM_ENCK;

            if(!l->full) mode &= (u16)~AX_MEDIUM_FD;

            return mode;
        default:
            mode = AX_MEDIUM_AC | AX_MEDIUM_RE | (l->full ? AX_MEDIUM_FD : 0) | (l->speed == 100 ? AX_MEDIUM_PS : 0);

            if(l->pause) mode |= AX_MEDIUM_TFC | AX_MEDIUM_RFC;

            return mode;
    }
}

static bool asix_link(struct usbnet *u)
{
    struct asix_state *s = state(u);
    struct phy_link    l = read_phy_link(u);

    if(l.up && !s->link)
    {
        s->medium = medium_mode(u, &l);
        ax_write_medium(u, s->medium);

        if(s->model == ASIX_AX88178 && s->phymode == PHY_MODE_MARVELL && s->ledmode) marvell_led_status(u, l.speed);

        dev_info(&u->dev, "link up, %u Mbit/s, %s duplex%s", l.speed, l.full ? "full" : "half",
                 l.pause ? ", flow control" : "");
    }
    else if(!l.up && s->link)
    {
        // The AX88772 and AX88172A stop their MAC while the link is down; the others keep their medium mode.
        if(s->model == ASIX_AX88772 || s->model == ASIX_AX88172A)
        {
            s->medium = 0;
            ax_write_medium(u, 0);
        }

        dev_info(&u->dev, "link down");
    }

    s->link = l.up;
    return l.up;
}

/** Counts a receive error, and logs the first ones and then one in a hundred. */
static void rx_error(struct usbnet *u, const char *what, u32 value, u32 offset)
{
    unsigned long errors = ++u->netdev->stats.rx_errors;

    u->netdev->stats.rx_frame_errors++;

    if(errors <= 3 || errors % 100 == 0)
        dev_err(&u->dev, "%s %x at offset %u of a transfer, %lu errors so far", what, (unsigned)value, (unsigned)offset,
                errors);
}

/** Forgets a frame being skipped and a split header, after the stream of headers was lost. */
static void rx_resync(struct asix_state *s)
{
    s->remaining  = 0;
    s->split_head = false;
    s->header     = 0;
}

/** The AX88172's transfers each hold one bare frame. */
static void ax88172_receive(struct usbnet *u, struct napi_struct *napi, const u8 *data, u32 length)
{ usbnet_deliver(u, napi, data, length); }

/**
 * The others' transfers hold frames each behind a header of their length and its complement, padded to 2 bytes. A
 * frame that does not end in its transfer is dropped, as a receive slot cannot be joined with the next: the rest of it,
 * at the start of the next transfer, is skipped. A header split between two transfers is joined.
 */
static void asix_receive(struct usbnet *u, struct napi_struct *napi, const u8 *data, u32 length)
{
    struct asix_state *s      = state(u);
    u32                offset = 0;

    // The rest of a dropped frame must be followed by a good header, else the stream was lost.
    if(s->remaining && ((s->remaining + 1u) & ~1u) + 4u <= length)
    {
        u32 header = usbnet_get32(data + ((s->remaining + 1u) & ~1u));

        if((header & 0x7FF) != (~header >> 16 & 0x7FF))
        {
            rx_error(u, "lost the frame headers, skipping", s->remaining, 0);
            rx_resync(s);
        }
    }

    while(offset + 2 <= length)
    {
        bool whole = false;

        if(!s->remaining)
        {
            if(length - offset == 2)
            {
                s->header     = usbnet_get16(data + offset);
                s->split_head = true;
                offset += 2;
                break;
            }

            if(s->split_head)
            {
                s->header |= (u32)usbnet_get16(data + offset) << 16;
                s->split_head = false;
                offset += 2;
            }
            else if(offset + 4 <= length)
            {
                s->header = usbnet_get32(data + offset);
                offset += 4;
            }
            else
                break;

            u16 size = s->header & 0x7FF;

            if(size != (~s->header >> 16 & 0x7FF))
            {
                rx_error(u, "bad frame header", s->header, offset);
                rx_resync(s);
                return;
            }

            if(size > AX_MAX_FRAME)
            {
                rx_error(u, "frame too long", size, offset);
                rx_resync(s);
                return;
            }

            s->remaining = size;
            whole        = true;
        }

        u32 copy;

        if(s->remaining > length - offset)
        {
            // The frame goes on in the next transfer: it is lost, and its rest will be skipped.
            copy = length - offset;
            s->remaining -= (u16)copy;

            if(whole) u->netdev->stats.rx_dropped++;
        }
        else
        {
            copy         = s->remaining;
            s->remaining = 0;

            if(whole && copy) usbnet_deliver(u, napi, data + offset, copy);
        }

        offset += (copy + 1) & ~1u;
    }

    if(offset != length)
    {
        rx_error(u, "transfer length", length, offset);
        rx_resync(s);
    }
}

/** The AX88172 takes bare frames; a transfer of whole packets is ended by a byte more, as Linux's usbnet does. */
static unsigned ax88172_wrap(struct usbnet *u, const u8 *frame, unsigned length)
{
    if(length + 1 > USBNET_TRANSFER) return 0;

    memcpy(u->tx, frame, length);

    if(u->out_max_packet && length % u->out_max_packet == 0) u->tx[length++] = 0;

    return length;
}

/** The others take a header of the length and its complement, and 4 bytes of padding after a whole packet's end. */
static unsigned asix_wrap(struct usbnet *u, const u8 *frame, unsigned length)
{
    if(length + 8 > USBNET_TRANSFER) return 0;

    usbnet_put32(u->tx, (u32)length | (u32)(length ^ 0xFFFF) << 16);
    memcpy(u->tx + 4, frame, length);

    unsigned transfer = length + 4;

    if(u->out_max_packet && transfer % u->out_max_packet == 0)
    {
        usbnet_put32(u->tx + transfer, 0xFFFF0000);
        transfer += 4;
    }

    return transfer;
}

static const struct usbnet_chip ax88172 = {
    .rx_size     = USBNET_TRANSFER,
    .init        = asix_init,
    .receive     = ax88172_receive,
    .wrap        = ax88172_wrap,
    .set_rx_mode = asix_set_rx_mode,
    .link        = asix_link,
};

/** Writes the address the chip takes frames for; the AX88172 has no request for it, and keeps its own. */
static int asix_set_address(struct usbnet *u, const u8 *mac)
{ return ax_write(u, AX_CMD_WRITE_NODE_ID, 0, 0, mac, ETH_ALEN) < 0 ? -EIO : 0; }

static const struct usbnet_chip ax88x7x = {
    .rx_size     = USBNET_TRANSFER,
    .init        = asix_init,
    .receive     = asix_receive,
    .wrap        = asix_wrap,
    .set_rx_mode = asix_set_rx_mode,
    .link        = asix_link,
    .set_address = asix_set_address,
};

/** The AX88172's GPIO toggles, by maker. */
#define AX88172_GPIO_DEFAULT 0x00130103u
#define AX88172_GPIO_DLINK   0x009F9D9Fu
#define AX88172_GPIO_HAWKING 0x001F1D1Fu

#define AX88172(vendor, product, gpio, card)  {vendor, product, &ax88172, ASIX_AX88172 | (gpio), card}
#define AX88X7X(vendor, product, flags, card) {vendor, product, &ax88x7x, flags, card}

static const struct usbnet_match devices[] = {
    AX88172(0x077B, 0x2226, AX88172_GPIO_DEFAULT, "Linksys USB200M (ASIX AX88172)"),
    AX88172(0x0846, 0x1040, AX88172_GPIO_DEFAULT, "Netgear FA120 (ASIX AX88172)"),
    AX88172(0x2001, 0x1A00, AX88172_GPIO_DLINK, "D-Link DUB-E100 (ASIX AX88172)"),
    AX88172(0x0B95, 0x1720, AX88172_GPIO_DEFAULT, "ASIX AX88172 USB Ethernet"),
    AX88172(0x07B8, 0x420A, AX88172_GPIO_HAWKING, "Hawking UF200 or TRENDnet TU2-ET100 (ASIX AX88172)"),
    AX88172(0x08DD, 0x90FF, AX88172_GPIO_DEFAULT, "Billionton USB2AR (ASIX AX88172)"),
    AX88172(0x0557, 0x2009, AX88172_GPIO_DEFAULT, "ATEN UC210T (ASIX AX88172)"),
    AX88172(0x0411, 0x003D, AX88172_GPIO_DEFAULT, "Buffalo LUA-U2-KTX (ASIX AX88172)"),
    AX88172(0x6189, 0x182D, AX88172_GPIO_DEFAULT, "Sitecom LN-029 (ASIX AX88172)"),
    AX88172(0x07AA, 0x0017, AX88172_GPIO_DEFAULT, "corega FEther USB2-TX (ASIX AX88172)"),
    AX88172(0x1189, 0x0893, AX88172_GPIO_DEFAULT, "Surecom EP-1427X-2 (ASIX AX88172)"),
    AX88172(0x1631, 0x6200, AX88172_GPIO_DEFAULT, "Goodway GWUSB2E (ASIX AX88172)"),
    AX88172(0x04F1, 0x3008, AX88172_GPIO_DEFAULT, "JVC MP-PRX1 Port Replicator (ASIX AX88172)"),
    AX88X7X(0x0B95, 0x172A, ASIX_AX88172A, "ASIX AX88172A USB Ethernet"),
    AX88X7X(0x08DD, 0x0114, ASIX_AX88178, "Billionton GUSB2AM-1G-B (ASIX AX88178)"),
    AX88X7X(0x0411, 0x006E, ASIX_AX88178, "Buffalo LUA-U2-GT (ASIX AX88178)"),
    AX88X7X(0x0DF6, 0x0056, ASIX_AX88178, "Sitecom LN-031 (ASIX AX88178)"),
    AX88X7X(0x0DF6, 0x061C, ASIX_AX88178, "Sitecom LN-028 (ASIX AX88178)"),
    AX88X7X(0x0B95, 0x1780, ASIX_AX88178, "ASIX AX88178 USB Gigabit Ethernet"),
    AX88X7X(0x0789, 0x0160, ASIX_AX88178, "Logitec LAN-GTJ/U2A (ASIX AX88178)"),
    AX88X7X(0x1737, 0x0039, ASIX_AX88178, "Linksys USB1000 (ASIX AX88178)"),
    AX88X7X(0x04BB, 0x0930, ASIX_AX88178, "I-O DATA ETG-US2 (ASIX AX88178)"),
    AX88X7X(0x050D, 0x5055, ASIX_AX88178, "Belkin F5D5055 (ASIX AX88178)"),
    AX88X7X(0x14EA, 0xAB11, ASIX_AX88178, "ABOCOM USB Gigabit Ethernet (ASIX AX88178)"),
    AX88X7X(0x1D2A, 0x0801, ASIX_AX88178 | ASIX_NO_PHY_INIT, "LyconSys FiberGecko 100 (ASIX AX88178)"),
    AX88X7X(0x17EF, 0x7203, ASIX_AX88772 | ASIX_EEPROM_MAC, "Lenovo U2L100P (ASIX AX88772B)"),
    AX88X7X(0x0B95, 0x772B, ASIX_AX88772 | ASIX_EEPROM_MAC, "ASIX AX88772B USB Ethernet"),
    AX88X7X(0x0B95, 0x7E2B, ASIX_AX88772 | ASIX_EEPROM_MAC, "ASUS USB Ethernet (ASIX AX88772B)"),
    AX88X7X(0x066B, 0x20F9, ASIX_AX88772 | ASIX_EEPROM_MAC, "USBLINK HG20F9 (ASIX AX88772B)"),
    AX88X7X(0x0B95, 0x7720, ASIX_AX88772, "ASIX AX88772 USB Ethernet"),
    AX88X7X(0x13B1, 0x0018, ASIX_AX88772, "Linksys USB200M rev. 2 (ASIX AX88772)"),
    AX88X7X(0x1557, 0x7720, ASIX_AX88772, "0Q0 cable Ethernet (ASIX AX88772)"),
    AX88X7X(0x07D1, 0x3C05, ASIX_AX88772, "D-Link DUB-E100 B1 (ASIX AX88772)"),
    AX88X7X(0x2001, 0x3C05, ASIX_AX88772, "D-Link DUB-E100 B1 (ASIX AX88772)"),
    AX88X7X(0x2001, 0x1A02, ASIX_AX88772, "D-Link DUB-E100 C1 (ASIX AX88772)"),
    AX88X7X(0x05AC, 0x1402, ASIX_AX88772, "Apple USB Ethernet Adapter (ASIX AX88772)"),
    AX88X7X(0x0B95, 0x772A, ASIX_AX88772, "Cables To Go USB Ethernet (ASIX AX88772A)"),
    AX88X7X(0x0DB0, 0xA877, ASIX_AX88772, "MSI USB Ethernet (ASIX AX88772A)"),
    {0},
};

/// The chips' IDs go in the .SYS for INSTALLHW (D175).
DOS64_DRIVER_HWIDS(DOS64_HWIDS_USB_ID, devices);

const char dos64_link_name[] = "ASIX";

const struct usbnet_module usbnet_module = {
    .chips   = devices,
    .waiting = "ASIX AX88172, AX88172A, AX88178 and AX88772 USB Ethernet adapters",
};