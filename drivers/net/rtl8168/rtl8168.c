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
 * @file rtl8168.c
 * @brief RTL8168.SYS: Realtek's RTL8168/RTL8111 gigabit Ethernet controllers and the RTL8411, the 8168B to 8168H.
 *
 * Written from Realtek's RTL8111/RTL8168 datasheets, on DOS64's Linux driver interface (D128): Linux's r8169 is
 * GPL-2.0-only, and the BSD re(4) drivers carry an advertising clause, so neither is ported. No emulator has these
 * chips and none was at hand, so the driver has never run (D134): it keeps to what every revision shares.
 *
 * Rings of 64 receive and 32 transmit descriptors in the C+ format (OWN, EOR, FS and LS above the length), with
 * 1536-byte buffers frames are copied in and out of, no offloads. The revision is read from TxConfig's XID bits, and
 * for the 8168D and later the PHY's microcode is loaded from linux-firmware's file for it (drivers/net/realtek), its
 * PHY registers reached through PHYAR, or through the PHY's OCP window on the 8168G and later, whose MAC microcode the
 * file also loads. The PHY's other per-revision tuning that Realtek's drivers do is not done.
 */

#define DRV_NAME        "rtl8168"
#define DOS64_LINK_NAME "RTL8168"

#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/pci.h>

#include "../realtek/firmware.h"

/// Registers.
#define REG_IDR0        0x00
#define REG_MAR0        0x08
#define REG_TX_DESC_LO  0x20
#define REG_TX_DESC_HI  0x24
#define REG_CMD         0x37
#define REG_TX_POLL     0x38
#define REG_IMR         0x3C
#define REG_ISR         0x3E
#define REG_TX_CONFIG   0x40
#define REG_RX_CONFIG   0x44
#define REG_9346CR      0x50
#define REG_CONFIG2     0x53
#define REG_PHYAR       0x60
#define REG_PHY_STATUS  0x6C
#define REG_MAC_OCP     0xB0
#define REG_PHY_OCP     0xB8
#define REG_RX_MAX_SIZE 0xDA
#define REG_CPLUS_CMD   0xE0
#define REG_RX_DESC_LO  0xE4
#define REG_RX_DESC_HI  0xE8
#define REG_MAX_TX_SIZE 0xEC

#define CMD_TE  0x04
#define CMD_RE  0x08
#define CMD_RST 0x10

#define TX_POLL_NPQ 0x40

#define INT_ROK     0x0001
#define INT_RER     0x0002
#define INT_TOK     0x0004
#define INT_TER     0x0008
#define INT_RDU     0x0010
#define INT_LINKCHG 0x0020
#define INT_FOVW    0x0040
#define INT_TDU     0x0080
#define INT_SYSERR  0x8000
#define INTERRUPTS  (INT_ROK | INT_RER | INT_TOK | INT_TER | INT_RDU | INT_LINKCHG | INT_FOVW | INT_SYSERR)

#define TX_CONFIG_IFG   (3U << 24)
#define TX_CONFIG_MXDMA (7U << 8)
#define TX_CONFIG_XID   0x7CF00000

#define RX_CONFIG_AAP          0x00000001
#define RX_CONFIG_APM          0x00000002
#define RX_CONFIG_AM           0x00000004
#define RX_CONFIG_AB           0x00000008
#define RX_CONFIG_MXDMA        (7U << 8)
#define RX_CONFIG_NO_THRESHOLD (7U << 13)

#define CONFIG2_MSI_ENABLE 0x20
#define UNLOCK             0xC0
#define PHY_STATUS_LINK    0x02

#define PHYAR_FLAG       0x80000000
#define OCP_FLAG         0x80000000
#define OCP_STD_PHY_BASE 0xA400

/// Descriptors.
#define DESC_OWN  0x80000000
#define DESC_EOR  0x40000000
#define DESC_FS   0x20000000
#define DESC_LS   0x10000000
#define RX_RES    0x00200000  ///< Error summary.
#define RX_LENGTH 0x00003FFF

#define RX_SLOTS 64
#define TX_SLOTS 32
#define BUFFER   1536

struct desc
{
    __le32 opts1;
    __le32 opts2;
    __le64 address;
};

struct shared
{
    struct desc rx[RX_SLOTS] __attribute__((aligned(256)));
    struct desc tx[TX_SLOTS] __attribute__((aligned(256)));
    u8          rx_buffers[RX_SLOTS][BUFFER];
    u8          tx_buffers[TX_SLOTS][BUFFER];
};

/** A revision: its XID in TxConfig, its name, its firmware file, and whether its PHY is reached through OCP. */
struct revision
{
    u32         xid;
    const char *name;
    const char *firmware;
    bool        ocp;
};

/// The revisions, from Realtek's datasheets and linux-firmware's file names; unknown ones get no firmware.
static const struct revision revisions[] = {
    {0x30000000,    "Realtek RTL8168B",                    NULL, false},
    {0x38000000,    "Realtek RTL8168B",                    NULL, false},
    {0x3C000000,    "Realtek RTL8168C",                    NULL, false},
    {0x3C200000,    "Realtek RTL8168C",                    NULL, false},
    {0x3C400000,   "Realtek RTL8168CP",                    NULL, false},
    {0x28100000,    "Realtek RTL8168D", "rtl_nic/rtl8168d-1.fw", false},
    {0x28200000,    "Realtek RTL8168D", "rtl_nic/rtl8168d-2.fw", false},
    {0x28300000,   "Realtek RTL8168DP",                    NULL, false},
    {0x2C100000,    "Realtek RTL8168E", "rtl_nic/rtl8168e-1.fw", false},
    {0x2C200000,    "Realtek RTL8168E", "rtl_nic/rtl8168e-2.fw", false},
    {0x2C800000, "Realtek RTL8168E-VL", "rtl_nic/rtl8168e-3.fw", false},
    {0x48000000,    "Realtek RTL8168F", "rtl_nic/rtl8168f-1.fw", false},
    {0x48100000,    "Realtek RTL8168F", "rtl_nic/rtl8168f-2.fw", false},
    {0x48800000,     "Realtek RTL8411",  "rtl_nic/rtl8411-1.fw", false},
    {0x4C000000,    "Realtek RTL8168G", "rtl_nic/rtl8168g-2.fw",  true},
    {0x50800000,   "Realtek RTL8168GU", "rtl_nic/rtl8168g-3.fw",  true},
    {0x5C800000,    "Realtek RTL8411B",  "rtl_nic/rtl8411-2.fw",  true},
    {0x54000000,    "Realtek RTL8168H", "rtl_nic/rtl8168h-1.fw",  true},
    {0x54100000,    "Realtek RTL8168H", "rtl_nic/rtl8168h-2.fw",  true},
};

static const struct revision unknown = {0, "Realtek RTL8168", NULL, true};

struct rtl8168
{
    struct pci_dev        *pdev;
    struct net_device     *netdev;
    struct napi_struct     napi;
    void __iomem          *io;
    const struct revision *revision;
    rtl_fw                 fw;
    u16                    ocp_base;
    struct shared         *shared;
    dma_addr_t             shared_dma;
    unsigned               rx_next, tx_next, tx_clean, tx_busy;
};

static u8 r8(struct rtl8168 *t, unsigned reg) { return ioread8((u8 __iomem *)t->io + reg); }

static u16 r16(struct rtl8168 *t, unsigned reg) { return ioread16((u8 __iomem *)t->io + reg); }

static u32 r32(struct rtl8168 *t, unsigned reg) { return ioread32((u8 __iomem *)t->io + reg); }

static void w8(struct rtl8168 *t, unsigned reg, u8 v) { iowrite8(v, (u8 __iomem *)t->io + reg); }

static void w16(struct rtl8168 *t, unsigned reg, u16 v) { iowrite16(v, (u8 __iomem *)t->io + reg); }

static void w32(struct rtl8168 *t, unsigned reg, u32 v) { iowrite32(v, (u8 __iomem *)t->io + reg); }

static u64 dma_of(struct rtl8168 *t, const void *pointer)
{ return t->shared_dma + (dma_addr_t)((const u8 *)pointer - (const u8 *)t->shared); }

/// The PHY through PHYAR (the 8168F and older), and the PHY's and the MAC's OCP windows (the 8168G and later).

static void phyar_write(struct rtl8168 *t, unsigned reg, u16 value)
{
    w32(t, REG_PHYAR, PHYAR_FLAG | (reg & 0x1F) << 16 | value);

    for(int i = 0; i < 2000 && (r32(t, REG_PHYAR) & PHYAR_FLAG); i++) udelay(25);

    udelay(20);
}

static u16 phyar_read(struct rtl8168 *t, unsigned reg)
{
    u32 value = 0;

    w32(t, REG_PHYAR, (reg & 0x1F) << 16);

    for(int i = 0; i < 2000; i++)
    {
        udelay(25);
        value = r32(t, REG_PHYAR);

        if(value & PHYAR_FLAG) break;
    }

    udelay(20);
    return (u16)value;
}

static void phy_ocp_write(struct rtl8168 *t, u16 reg, u16 value)
{
    w32(t, REG_PHY_OCP, OCP_FLAG | (u32)(reg >> 1) << 16 | value);

    for(int i = 0; i < 2000 && (r32(t, REG_PHY_OCP) & OCP_FLAG); i++) udelay(1);
}

static u16 phy_ocp_read(struct rtl8168 *t, u16 reg)
{
    u32 value = 0;

    w32(t, REG_PHY_OCP, (u32)(reg >> 1) << 16);

    for(int i = 0; i < 2000; i++)
    {
        udelay(1);
        value = r32(t, REG_PHY_OCP);

        if(value & OCP_FLAG) break;
    }

    return (u16)value;
}

static void mac_ocp_write(struct rtl8168 *t, u16 reg, u16 value)
{ w32(t, REG_MAC_OCP, OCP_FLAG | (u32)(reg >> 1) << 16 | value); }

static u16 mac_ocp_read(struct rtl8168 *t, u16 reg)
{
    w32(t, REG_MAC_OCP, (u32)(reg >> 1) << 16);
    return (u16)r32(t, REG_MAC_OCP);
}

/** A standard PHY register, paged by register 1Fh as the firmware's programs page it. */
static void mii_write(struct rtl8168 *t, unsigned reg, u16 value)
{
    if(!t->revision->ocp)
    {
        phyar_write(t, reg, value);
        return;
    }

    if(reg == 0x1F)
    {
        t->ocp_base = value ? (u16)(value << 4) : OCP_STD_PHY_BASE;
        return;
    }

    if(t->ocp_base != OCP_STD_PHY_BASE) reg -= 0x10;

    phy_ocp_write(t, (u16)(t->ocp_base + reg * 2), value);
}

static u16 mii_read(struct rtl8168 *t, unsigned reg)
{
    if(!t->revision->ocp) return phyar_read(t, reg);

    if(reg == 0x1F) return t->ocp_base == OCP_STD_PHY_BASE ? 0 : (u16)(t->ocp_base >> 4);

    if(t->ocp_base != OCP_STD_PHY_BASE) reg -= 0x10;

    return phy_ocp_read(t, (u16)(t->ocp_base + reg * 2));
}

static u16 fw_phy_read(void *context, unsigned reg) { return mii_read(context, reg); }

static void fw_phy_write(void *context, unsigned reg, u16 value) { mii_write(context, reg, value); }

static u16 fw_mac_read(void *context, unsigned reg)
{
    struct rtl8168 *t = context;

    return mac_ocp_read(t, (u16)(t->ocp_base + reg));
}

static void fw_mac_write(void *context, unsigned reg, u16 value)
{
    struct rtl8168 *t = context;

    if(reg == 0x1F)
        t->ocp_base = (u16)(value << 4);
    else
        mac_ocp_write(t, (u16)(t->ocp_base + reg), value);
}

/** Runs the firmware file's program, then waits for the PHY's reset it may have started. */
static void apply_firmware(struct rtl8168 *t)
{
    if(!t->fw.code) return;

    const rtl_fw_access access = {t, fw_phy_read, fw_phy_write, t->revision->ocp ? fw_mac_read : NULL,
                                  t->revision->ocp ? fw_mac_write : NULL};

    t->ocp_base = OCP_STD_PHY_BASE;

    if(!t->revision->ocp) phyar_write(t, 0x1F, 0);

    rtl_fw_run(&t->fw, &access);
    t->ocp_base = OCP_STD_PHY_BASE;

    if(!t->revision->ocp) phyar_write(t, 0x1F, 0);

    for(int i = 0; i < 600 && (mii_read(t, 0) & 0x8000); i++) mdelay(1);
}

/// The chip.

static void reset(struct rtl8168 *t)
{
    w16(t, REG_IMR, 0);
    w8(t, REG_CMD, CMD_RST);

    for(int i = 0; i < 1000 && (r8(t, REG_CMD) & CMD_RST); i++) udelay(10);
}

static void check_link(struct rtl8168 *t)
{
    bool up = r8(t, REG_PHY_STATUS) & PHY_STATUS_LINK;

    if(up && !netif_carrier_ok(t->netdev))
        netif_carrier_on(t->netdev);
    else if(!up && netif_carrier_ok(t->netdev))
        netif_carrier_off(t->netdev);
}

static u32 rx_config(struct rtl8168 *t)
{
    return RX_CONFIG_NO_THRESHOLD | RX_CONFIG_MXDMA | RX_CONFIG_AB | RX_CONFIG_AM | RX_CONFIG_APM |
           (t->netdev->flags & IFF_PROMISC ? RX_CONFIG_AAP : 0);
}

static void rx_give(struct rtl8168 *t, unsigned slot)
{
    struct desc *d = &t->shared->rx[slot];

    d->address = cpu_to_le64(dma_of(t, t->shared->rx_buffers[slot]));
    d->opts2   = 0;
    dma_wmb();
    WRITE_ONCE(d->opts1, cpu_to_le32(DESC_OWN | (slot == RX_SLOTS - 1 ? DESC_EOR : 0) | BUFFER));
}

static void start_chip(struct rtl8168 *t)
{
    struct shared *s = t->shared;
    const u8      *a = t->netdev->dev_addr;

    reset(t);
    apply_firmware(t);

    for(unsigned i = 0; i < RX_SLOTS; i++) rx_give(t, i);

    memset(s->tx, 0, sizeof(s->tx));
    s->tx[TX_SLOTS - 1].opts1 = cpu_to_le32(DESC_EOR);
    t->rx_next = t->tx_next = t->tx_clean = t->tx_busy = 0;
    wmb();

    w8(t, REG_9346CR, UNLOCK);
    w8(t, REG_CONFIG2, r8(t, REG_CONFIG2) | CONFIG2_MSI_ENABLE);
    w32(t, REG_IDR0, (u32)a[0] | (u32)a[1] << 8 | (u32)a[2] << 16 | (u32)a[3] << 24);
    w32(t, REG_IDR0 + 4, (u32)a[4] | (u32)a[5] << 8);
    w16(t, REG_CPLUS_CMD, r16(t, REG_CPLUS_CMD));
    w16(t, REG_RX_MAX_SIZE, BUFFER);
    w8(t, REG_MAX_TX_SIZE, 0x3F);

    u64 rx = dma_of(t, s->rx), tx = dma_of(t, s->tx);

    w32(t, REG_TX_DESC_LO, (u32)tx);
    w32(t, REG_TX_DESC_HI, (u32)(tx >> 32));
    w32(t, REG_RX_DESC_LO, (u32)rx);
    w32(t, REG_RX_DESC_HI, (u32)(rx >> 32));

    // Transmit and receive on before their configuration, as the 8168's datasheets ask.
    w8(t, REG_CMD, CMD_TE | CMD_RE);
    w32(t, REG_TX_CONFIG, TX_CONFIG_IFG | TX_CONFIG_MXDMA);

    // Every multicast group passes the hash filter: the stack sorts them out.
    w32(t, REG_MAR0, ~0U);
    w32(t, REG_MAR0 + 4, ~0U);
    w32(t, REG_RX_CONFIG, rx_config(t));
    w8(t, REG_9346CR, 0);

    w16(t, REG_ISR, 0xFFFF);
    w16(t, REG_IMR, INTERRUPTS);
}

static void reclaim_tx(struct rtl8168 *t)
{
    while(t->tx_busy)
    {
        struct desc *d     = &t->shared->tx[t->tx_clean];
        u32          opts1 = le32_to_cpu(READ_ONCE(d->opts1));

        if(opts1 & DESC_OWN) break;

        t->netdev->stats.tx_packets++;
        t->netdev->stats.tx_bytes += opts1 & RX_LENGTH;
        t->tx_clean = (t->tx_clean + 1) % TX_SLOTS;
        t->tx_busy--;
    }

    if(netif_queue_stopped(t->netdev) && t->tx_busy < TX_SLOTS) netif_wake_queue(t->netdev);
}

static int rtl8168_poll(struct napi_struct *napi, int budget)
{
    struct rtl8168 *t    = container_of(napi, struct rtl8168, napi);
    int             done = 0;

    reclaim_tx(t);

    while(done < budget)
    {
        struct desc *d      = &t->shared->rx[t->rx_next];
        u32          status = le32_to_cpu(READ_ONCE(d->opts1));

        if(status & DESC_OWN) break;

        dma_rmb();

        unsigned length = status & RX_LENGTH;  // With the checksum.

        if((status & (DESC_FS | DESC_LS | RX_RES)) != (DESC_FS | DESC_LS) || length < ETH_ZLEN + ETH_FCS_LEN ||
           length > BUFFER)
            t->netdev->stats.rx_errors++;
        else
        {
            length -= ETH_FCS_LEN;

            struct sk_buff *skb = netdev_alloc_skb_ip_align(t->netdev, length);

            if(skb)
            {
                skb_put_data(skb, t->shared->rx_buffers[t->rx_next], length);
                skb->protocol = eth_type_trans(skb, t->netdev);
                t->netdev->stats.rx_packets++;
                t->netdev->stats.rx_bytes += length;
                napi_gro_receive(napi, skb);
            }
            else
                t->netdev->stats.rx_dropped++;
        }

        rx_give(t, t->rx_next);
        t->rx_next = (t->rx_next + 1) % RX_SLOTS;
        done++;
    }

    if(done < budget)
    {
        napi_complete_done(napi, done);
        w16(t, REG_IMR, INTERRUPTS);
    }

    return done;
}

static irqreturn_t rtl8168_interrupt(int irq, void *context)
{
    struct rtl8168 *t = context;
    (void)irq;

    u16 status = r16(t, REG_ISR);

    if(!status || status == 0xFFFF) return IRQ_NONE;

    w16(t, REG_IMR, 0);
    w16(t, REG_ISR, status);

    if(status & INT_LINKCHG) check_link(t);

    if(status & (INT_RDU | INT_FOVW)) t->netdev->stats.rx_over_errors++;

    napi_schedule(&t->napi);
    return IRQ_HANDLED;
}

static netdev_tx_t rtl8168_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct rtl8168 *t = netdev_priv(netdev);

    reclaim_tx(t);

    if(skb->len > BUFFER)
    {
        netdev->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }

    if(t->tx_busy == TX_SLOTS)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    unsigned     slot   = t->tx_next;
    unsigned     length = skb->len < ETH_ZLEN ? ETH_ZLEN : skb->len;
    u8          *buffer = t->shared->tx_buffers[slot];
    struct desc *d      = &t->shared->tx[slot];

    memcpy(buffer, skb->data, skb->len);

    if(length > skb->len) memset(buffer + skb->len, 0, length - skb->len);

    dev_consume_skb_any(skb);

    d->address = cpu_to_le64(dma_of(t, buffer));
    d->opts2   = 0;
    dma_wmb();
    WRITE_ONCE(d->opts1, cpu_to_le32(DESC_OWN | DESC_FS | DESC_LS | (slot == TX_SLOTS - 1 ? DESC_EOR : 0) | length));
    wmb();

    t->tx_next = (slot + 1) % TX_SLOTS;
    t->tx_busy++;
    w8(t, REG_TX_POLL, TX_POLL_NPQ);

    if(t->tx_busy == TX_SLOTS) netif_stop_queue(netdev);

    return NETDEV_TX_OK;
}

static void rtl8168_set_rx_mode(struct net_device *netdev)
{
    struct rtl8168 *t = netdev_priv(netdev);

    if(netif_running(netdev)) w32(t, REG_RX_CONFIG, rx_config(t));
}

static int rtl8168_open(struct net_device *netdev)
{
    struct rtl8168 *t = netdev_priv(netdev);

    start_chip(t);
    napi_enable(&t->napi);
    netif_start_queue(netdev);
    check_link(t);
    return 0;
}

static int rtl8168_stop(struct net_device *netdev)
{
    struct rtl8168 *t = netdev_priv(netdev);

    reset(t);
    netif_stop_queue(netdev);
    napi_disable(&t->napi);
    netif_carrier_off(netdev);
    return 0;
}

static const struct net_device_ops rtl8168_ops = {
    .ndo_open        = rtl8168_open,
    .ndo_stop        = rtl8168_stop,
    .ndo_start_xmit  = rtl8168_xmit,
    .ndo_set_rx_mode = rtl8168_set_rx_mode,
};

static const struct revision *identify(struct rtl8168 *t)
{
    u32 xid = r32(t, REG_TX_CONFIG) & TX_CONFIG_XID;

    for(unsigned i = 0; i < ARRAY_SIZE(revisions); i++)
        if(revisions[i].xid == xid) return &revisions[i];

    dev_warn(&t->pdev->dev, "unknown revision %08x: driven as an 8168G or later, without firmware", xid);
    return &unknown;
}

static int rtl8168_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    (void)id;

    if(pci_enable_device(pdev)) return -ENODEV;

    pci_set_master(pdev);

    struct net_device *netdev = alloc_etherdev(sizeof(struct rtl8168));

    if(!netdev) return -ENOMEM;

    struct rtl8168 *t = netdev_priv(netdev);
    int             r = -ENODEV;
    u8              mac[ETH_ALEN];

    t->pdev   = pdev;
    t->netdev = netdev;
    SET_NETDEV_DEV(netdev, &pdev->dev);
    pci_set_drvdata(pdev, t);

    // The registers in memory in BAR 2 (the 8168's 64-bit BAR), else BAR 1, else the ports in BAR 0.
    if(pci_resource_flags(pdev, 2) & IORESOURCE_MEM)
        t->io = pci_iomap(pdev, 2, 0x100);
    else if(pci_resource_flags(pdev, 1) & IORESOURCE_MEM)
        t->io = pci_iomap(pdev, 1, 0x100);
    else
        t->io = pci_iomap(pdev, 0, 0x100);

    if(!t->io) goto fail;

    t->revision = identify(t);
    t->ocp_base = OCP_STD_PHY_BASE;

    if(t->revision->firmware && rtl_fw_load(&t->fw, t->revision->firmware, &pdev->dev) == 0)
        dev_info(&pdev->dev, "firmware %s", t->fw.version);

    for(int i = 0; i < ETH_ALEN; i++) mac[i] = r8(t, REG_IDR0 + (unsigned)i);

    if(is_valid_ether_addr(mac))
        eth_hw_addr_set(netdev, mac);
    else
        eth_hw_addr_random(netdev);

    r         = -ENOMEM;
    t->shared = dma_alloc_coherent(&pdev->dev, sizeof(struct shared), &t->shared_dma, GFP_KERNEL);

    if(!t->shared) goto fail;

    reset(t);

    if((r = request_irq(pdev->irq, rtl8168_interrupt, IRQF_SHARED, DRV_NAME, t)) < 0) goto fail;

    netdev->netdev_ops = &rtl8168_ops;
    netdev->dos64_card = t->revision->name;
    netif_napi_add(netdev, &t->napi, rtl8168_poll);
    netif_carrier_off(netdev);

    if((r = register_netdev(netdev)) < 0)
    {
        free_irq(pdev->irq, t);
        goto fail;
    }

    return 0;

fail:
    rtl_fw_release(&t->fw);

    if(t->shared) dma_free_coherent(&pdev->dev, sizeof(struct shared), t->shared, t->shared_dma);

    free_netdev(netdev);
    return r;
}

static void rtl8168_remove(struct pci_dev *pdev)
{
    struct rtl8168 *t = pci_get_drvdata(pdev);

    unregister_netdev(t->netdev);
    free_irq(pdev->irq, t);
    reset(t);
    rtl_fw_release(&t->fw);
    dma_free_coherent(&pdev->dev, sizeof(struct shared), t->shared, t->shared_dma);
    free_netdev(t->netdev);
}

static const struct pci_device_id rtl8168_ids[] = {
    {PCI_DEVICE(0x10EC, 0x8168)},  // Realtek RTL8168/RTL8111
    {PCI_DEVICE(0x10EC, 0x8161)},  // Realtek RTL8168, another ID
    {PCI_DEVICE(0x10EC, 0x8162)},  // Realtek RTL8168KB
    {PCI_DEVICE(0x10EC, 0x2502)},  // Realtek RTL8168 variant
    {PCI_DEVICE(0x10EC, 0x2600)},  // Realtek Killer E2600
    {0},
};

MODULE_DEVICE_TABLE(pci, rtl8168_ids);

static struct pci_driver rtl8168_driver = {
    .name     = DRV_NAME,
    .id_table = rtl8168_ids,
    .probe    = rtl8168_probe,
    .remove   = rtl8168_remove,
};

module_pci_driver(rtl8168_driver);