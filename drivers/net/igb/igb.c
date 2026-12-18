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
 * @file igb.c
 * @brief IGB.SYS: Intel's 82575, 82576, 82580, I350 and I210/I211 gigabit Ethernet controllers.
 *
 * Written from Intel's 82576 datasheet, on DOS64's Linux driver interface (D128): Linux's igb is GPL-2.0-only, so it is
 * not ported. Queue 0 only, with advanced descriptors, which these controllers use (QEMU's igb takes no legacy ones):
 * a receive ring of 128 one-buffer descriptors and a transmit ring of 64 data descriptors, 2 KiB buffers frames are
 * copied in and out of, no offloads. Interrupts go through ICR and IMS, at their legacy addresses, which every one of
 * them has; with MSI-X, GPIE is left out of MSI-X mode, so every cause comes on vector 0. After the reset, the PHY is
 * told to negotiate again, which brings the link up.
 */

#define DRV_NAME        "igb"
#define DOS64_LINK_NAME "IGB"

#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/pci.h>

/// Registers.
#define REG_CTRL   0x00000
#define REG_STATUS 0x00008
#define REG_EERD   0x00014
#define REG_MDIC   0x00020
#define REG_ICR    0x000C0
#define REG_IMS    0x000D0
#define REG_IMC    0x000D8
#define REG_RCTL   0x00100
#define REG_TCTL   0x00400
#define REG_GPIE   0x01514
#define REG_EIMC   0x01528
#define REG_MTA    0x05200
#define REG_RAL0   0x05400
#define REG_RAH0   0x05404
#define REG_RDBAL  0x0C000
#define REG_RDBAH  0x0C004
#define REG_RDLEN  0x0C008
#define REG_SRRCTL 0x0C00C
#define REG_RDH    0x0C010
#define REG_RDT    0x0C018
#define REG_RXDCTL 0x0C028
#define REG_TDBAL  0x0E000
#define REG_TDBAH  0x0E004
#define REG_TDLEN  0x0E008
#define REG_TDH    0x0E010
#define REG_TDT    0x0E018
#define REG_TXDCTL 0x0E028

#define CTRL_SLU 0x00000040
#define CTRL_RST 0x04000000

#define STATUS_LU 0x00000002

#define MDIC_REG_SHIFT 16
#define MDIC_PHY_SHIFT 21
#define MDIC_OP_WRITE  0x04000000
#define MDIC_READY     0x10000000
#define PHY_ADDRESS    1
#define MII_BMCR       0
#define BMCR_ANRESTART 0x0200
#define BMCR_AUTOEN    0x1000

#define EERD_START      0x00000001
#define EERD_DONE       0x00000002
#define EERD_ADDR_SHIFT 2
#define EERD_DATA_SHIFT 16

#define ICR_TXDW   0x00000001
#define ICR_LSC    0x00000004
#define ICR_RXDMT0 0x00000010
#define ICR_RXO    0x00000040
#define ICR_RXT0   0x00000080
#define INTERRUPTS (ICR_TXDW | ICR_LSC | ICR_RXDMT0 | ICR_RXO | ICR_RXT0)

#define RCTL_EN    0x00000002
#define RCTL_UPE   0x00000008
#define RCTL_MPE   0x00000010
#define RCTL_BAM   0x00008000
#define RCTL_SECRC 0x04000000

#define TCTL_EN   0x00000002
#define TCTL_PSP  0x00000008
#define TCTL_CT   0x000000F0
#define TCTL_COLD 0x0003F000

#define SRRCTL_BSIZEPKT_2K     2  ///< In 1 KiB units.
#define SRRCTL_DESCTYPE_ONEBUF 0x02000000
#define SRRCTL_DROP_EN         0x80000000

#define DCTL_ENABLE 0x02000000

#define RAH_AV 0x80000000

/// Descriptors.
#define RXD_DD     0x00000001
#define RXD_EOP    0x00000002
#define RXD_ERRORS 0xFFF00000

#define TXD_DTYP_DATA    0x00300000
#define TXD_EOP          0x01000000
#define TXD_IFCS         0x02000000
#define TXD_RS           0x08000000
#define TXD_DEXT         0x20000000
#define TXD_DD           0x00000001  ///< In olinfo_status, written back.
#define TXD_PAYLEN_SHIFT 14

#define RX_SLOTS 128
#define TX_SLOTS 64
#define BUFFER   2048

/** An advanced receive descriptor: the buffer's address to read, the frame's status and length when written back. */
union rx_desc
{
    struct
    {
        __le64 packet;
        __le64 header;
    } read;

    struct
    {
        __le32 info;
        __le32 rss;
        __le32 status_error;
        __le16 length;
        __le16 vlan;
    } wb;
};

struct tx_desc
{
    __le64 address;
    __le32 cmd_type_len;
    __le32 olinfo_status;
};

struct shared
{
    union rx_desc  rx[RX_SLOTS];
    struct tx_desc tx[TX_SLOTS];
    u8             rx_buffers[RX_SLOTS][BUFFER];
    u8             tx_buffers[TX_SLOTS][BUFFER];
};

struct igb
{
    struct pci_dev    *pdev;
    struct net_device *netdev;
    struct napi_struct napi;
    void __iomem      *io;
    struct shared     *shared;
    dma_addr_t         shared_dma;
    unsigned           rx_next;
    unsigned           tx_next, tx_clean, tx_busy;
};

static u32 r32(struct igb *g, unsigned reg) { return ioread32((u8 __iomem *)g->io + reg); }

static void w32(struct igb *g, unsigned reg, u32 v) { iowrite32(v, (u8 __iomem *)g->io + reg); }

static u64 dma_of(struct igb *g, const void *pointer)
{ return g->shared_dma + (dma_addr_t)((const u8 *)pointer - (const u8 *)g->shared); }

static void reset(struct igb *g)
{
    w32(g, REG_IMC, ~0U);
    w32(g, REG_EIMC, ~0U);
    w32(g, REG_RCTL, 0);
    w32(g, REG_TCTL, TCTL_PSP);
    mdelay(10);
    w32(g, REG_CTRL, r32(g, REG_CTRL) | CTRL_RST);
    mdelay(10);

    for(int i = 0; i < 100 && (r32(g, REG_CTRL) & CTRL_RST); i++) mdelay(1);

    w32(g, REG_IMC, ~0U);
    r32(g, REG_ICR);
}

/** Writes a PHY register through MDIC. */
static void phy_write(struct igb *g, unsigned reg, u16 value)
{
    w32(g, REG_MDIC, value | (u32)reg << MDIC_REG_SHIFT | PHY_ADDRESS << MDIC_PHY_SHIFT | MDIC_OP_WRITE);

    for(int i = 0; i < 1000 && !(r32(g, REG_MDIC) & MDIC_READY); i++) udelay(10);
}

static u16 nvm_read(struct igb *g, unsigned word)
{
    w32(g, REG_EERD, (u32)word << EERD_ADDR_SHIFT | EERD_START);

    for(int i = 0; i < 10000; i++)
    {
        u32 value = r32(g, REG_EERD);

        if(value & EERD_DONE) return (u16)(value >> EERD_DATA_SHIFT);

        udelay(5);
    }

    return 0xFFFF;
}

static void rx_give(struct igb *g, unsigned slot)
{
    union rx_desc *d = &g->shared->rx[slot];

    d->read.packet = cpu_to_le64(dma_of(g, g->shared->rx_buffers[slot]));
    d->read.header = 0;
}

static void check_link(struct igb *g)
{
    bool up = r32(g, REG_STATUS) & STATUS_LU;

    if(up && !netif_carrier_ok(g->netdev))
        netif_carrier_on(g->netdev);
    else if(!up && netif_carrier_ok(g->netdev))
        netif_carrier_off(g->netdev);
}

static u32 rx_control(struct igb *g)
{
    // Every multicast group passes (MPE): the stack sorts them out.
    return RCTL_EN | RCTL_BAM | RCTL_MPE | RCTL_SECRC | (g->netdev->flags & IFF_PROMISC ? RCTL_UPE : 0);
}

static int start_chip(struct igb *g)
{
    const u8 *a = g->netdev->dev_addr;

    reset(g);

    w32(g, REG_RAL0, (u32)a[0] | (u32)a[1] << 8 | (u32)a[2] << 16 | (u32)a[3] << 24);
    w32(g, REG_RAH0, (u32)a[4] | (u32)a[5] << 8 | RAH_AV);

    for(unsigned i = 0; i < 128; i++) w32(g, REG_MTA + 4 * i, 0);

    for(unsigned i = 0; i < RX_SLOTS; i++) rx_give(g, i);

    memset(g->shared->tx, 0, sizeof(g->shared->tx));
    g->rx_next = g->tx_next = g->tx_clean = g->tx_busy = 0;
    wmb();

    w32(g, REG_CTRL, r32(g, REG_CTRL) | CTRL_SLU);
    w32(g, REG_GPIE, 0);

    // The reset leaves the link down until the PHY negotiates again.
    phy_write(g, MII_BMCR, BMCR_AUTOEN | BMCR_ANRESTART);

    // Receive queue 0, enabled before its tail is set.
    u64 rx = dma_of(g, g->shared->rx);

    w32(g, REG_RDBAL, (u32)rx);
    w32(g, REG_RDBAH, (u32)(rx >> 32));
    w32(g, REG_RDLEN, sizeof(g->shared->rx));
    w32(g, REG_SRRCTL, SRRCTL_BSIZEPKT_2K | SRRCTL_DESCTYPE_ONEBUF | SRRCTL_DROP_EN);
    w32(g, REG_RDH, 0);
    w32(g, REG_RDT, 0);
    w32(g, REG_RXDCTL, r32(g, REG_RXDCTL) | DCTL_ENABLE);

    for(int i = 0; i < 100 && !(r32(g, REG_RXDCTL) & DCTL_ENABLE); i++) mdelay(1);

    w32(g, REG_RDT, RX_SLOTS - 1);

    u64 tx = dma_of(g, g->shared->tx);

    w32(g, REG_TDBAL, (u32)tx);
    w32(g, REG_TDBAH, (u32)(tx >> 32));
    w32(g, REG_TDLEN, sizeof(g->shared->tx));
    w32(g, REG_TDH, 0);
    w32(g, REG_TDT, 0);
    w32(g, REG_TXDCTL, r32(g, REG_TXDCTL) | DCTL_ENABLE);

    for(int i = 0; i < 100 && !(r32(g, REG_TXDCTL) & DCTL_ENABLE); i++) mdelay(1);

    w32(g, REG_TCTL, TCTL_EN | TCTL_PSP | TCTL_CT | TCTL_COLD);
    w32(g, REG_RCTL, rx_control(g));

    r32(g, REG_ICR);
    w32(g, REG_IMS, INTERRUPTS);
    return 0;
}

static void reclaim_tx(struct igb *g)
{
    while(g->tx_busy)
    {
        struct tx_desc *d = &g->shared->tx[g->tx_clean];

        if(!(le32_to_cpu(READ_ONCE(d->olinfo_status)) & TXD_DD)) break;

        g->netdev->stats.tx_packets++;
        g->netdev->stats.tx_bytes += le32_to_cpu(d->cmd_type_len) & 0xFFFF;
        g->tx_clean = (g->tx_clean + 1) % TX_SLOTS;
        g->tx_busy--;
    }

    if(netif_queue_stopped(g->netdev) && g->tx_busy < TX_SLOTS - 1) netif_wake_queue(g->netdev);
}

static int igb_poll(struct napi_struct *napi, int budget)
{
    struct igb *g    = container_of(napi, struct igb, napi);
    int         done = 0;

    reclaim_tx(g);

    while(done < budget)
    {
        union rx_desc *d      = &g->shared->rx[g->rx_next];
        u32            status = le32_to_cpu(READ_ONCE(d->wb.status_error));

        if(!(status & RXD_DD)) break;

        dma_rmb();

        unsigned length = le16_to_cpu(d->wb.length);

        if(!(status & RXD_EOP) || (status & RXD_ERRORS) || length < ETH_HLEN || length > BUFFER)
            g->netdev->stats.rx_errors++;
        else
        {
            struct sk_buff *skb = netdev_alloc_skb_ip_align(g->netdev, length);

            if(skb)
            {
                skb_put_data(skb, g->shared->rx_buffers[g->rx_next], length);
                skb->protocol = eth_type_trans(skb, g->netdev);
                g->netdev->stats.rx_packets++;
                g->netdev->stats.rx_bytes += length;
                napi_gro_receive(napi, skb);
            }
            else
                g->netdev->stats.rx_dropped++;
        }

        // Given back as the new tail: the controller owns everything up to it.
        rx_give(g, g->rx_next);
        wmb();
        w32(g, REG_RDT, g->rx_next);
        g->rx_next = (g->rx_next + 1) % RX_SLOTS;
        done++;
    }

    if(done < budget)
    {
        napi_complete_done(napi, done);
        w32(g, REG_IMS, INTERRUPTS);
    }

    return done;
}

static irqreturn_t igb_interrupt(int irq, void *context)
{
    struct igb *g = context;
    (void)irq;

    u32 cause = r32(g, REG_ICR);

    if(!cause || cause == 0xFFFFFFFF) return IRQ_NONE;

    w32(g, REG_ICR, cause);

    if(cause & ICR_LSC) check_link(g);

    if(cause & ICR_RXO) g->netdev->stats.rx_over_errors++;

    w32(g, REG_IMC, ~0U);
    napi_schedule(&g->napi);
    return IRQ_HANDLED;
}

static netdev_tx_t igb_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct igb *g = netdev_priv(netdev);

    reclaim_tx(g);

    if(skb->len > BUFFER)
    {
        netdev->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }

    if(g->tx_busy >= TX_SLOTS - 1)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    unsigned        slot   = g->tx_next;
    unsigned        length = skb->len < ETH_ZLEN ? ETH_ZLEN : skb->len;
    u8             *buffer = g->shared->tx_buffers[slot];
    struct tx_desc *d      = &g->shared->tx[slot];

    memcpy(buffer, skb->data, skb->len);

    if(length > skb->len) memset(buffer + skb->len, 0, length - skb->len);

    dev_consume_skb_any(skb);

    d->address       = cpu_to_le64(dma_of(g, buffer));
    d->cmd_type_len  = cpu_to_le32(length | TXD_DTYP_DATA | TXD_DEXT | TXD_EOP | TXD_IFCS | TXD_RS);
    d->olinfo_status = cpu_to_le32(length << TXD_PAYLEN_SHIFT);
    wmb();

    g->tx_next = (slot + 1) % TX_SLOTS;
    g->tx_busy++;
    w32(g, REG_TDT, g->tx_next);

    if(g->tx_busy >= TX_SLOTS - 1) netif_stop_queue(netdev);

    return NETDEV_TX_OK;
}

static void igb_set_rx_mode(struct net_device *netdev)
{
    struct igb *g = netdev_priv(netdev);

    if(netif_running(netdev)) w32(g, REG_RCTL, rx_control(g));
}

static int igb_open(struct net_device *netdev)
{
    struct igb *g = netdev_priv(netdev);
    int         r = start_chip(g);

    if(r) return r;

    napi_enable(&g->napi);
    netif_start_queue(netdev);
    check_link(g);
    return 0;
}

static int igb_stop(struct net_device *netdev)
{
    struct igb *g = netdev_priv(netdev);

    w32(g, REG_IMC, ~0U);
    w32(g, REG_RCTL, 0);
    w32(g, REG_TCTL, TCTL_PSP);
    netif_stop_queue(netdev);
    napi_disable(&g->napi);
    netif_carrier_off(netdev);
    return 0;
}

static const struct net_device_ops igb_ops = {
    .ndo_open        = igb_open,
    .ndo_stop        = igb_stop,
    .ndo_start_xmit  = igb_xmit,
    .ndo_set_rx_mode = igb_set_rx_mode,
};

/// The cards' names, for the announcement (D135).
static const char *const card_names[] = {
    "Intel 82575", "Intel 82576", "Intel 82580", "Intel I350", "Intel I210", "Intel I211",
};

static int igb_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    if(pci_enable_device(pdev)) return -ENODEV;

    pci_set_master(pdev);

    struct net_device *netdev = alloc_etherdev(sizeof(struct igb));

    if(!netdev) return -ENOMEM;

    struct igb *g = netdev_priv(netdev);
    int         r = -ENODEV;
    u8          mac[ETH_ALEN];

    g->pdev   = pdev;
    g->netdev = netdev;
    SET_NETDEV_DEV(netdev, &pdev->dev);
    pci_set_drvdata(pdev, g);

    g->io = pci_iomap(pdev, 0, 0x20000);

    if(!g->io) goto fail;

    reset(g);

    // The address the NVM loaded into the first receive address, else the NVM's first three words.
    u32 low = r32(g, REG_RAL0), high = r32(g, REG_RAH0);

    for(int i = 0; i < 4; i++) mac[i] = (u8)(low >> (8 * i));

    mac[4] = (u8)high;
    mac[5] = (u8)(high >> 8);

    if(!is_valid_ether_addr(mac))
        for(unsigned i = 0; i < 3; i++)
        {
            u16 word = nvm_read(g, i);

            mac[2 * i]     = (u8)word;
            mac[2 * i + 1] = (u8)(word >> 8);
        }

    if(is_valid_ether_addr(mac))
        eth_hw_addr_set(netdev, mac);
    else
        eth_hw_addr_random(netdev);

    r         = -ENOMEM;
    g->shared = dma_alloc_coherent(&pdev->dev, sizeof(struct shared), &g->shared_dma, GFP_KERNEL);

    if(!g->shared) goto fail;

    if((r = request_irq(pdev->irq, igb_interrupt, IRQF_SHARED, DRV_NAME, g)) < 0) goto fail;

    netdev->netdev_ops = &igb_ops;
    netdev->dos64_card = card_names[id->driver_data];
    netif_napi_add(netdev, &g->napi, igb_poll);
    netif_carrier_off(netdev);

    if((r = register_netdev(netdev)) < 0)
    {
        free_irq(pdev->irq, g);
        goto fail;
    }

    return 0;

fail:
    if(g->shared) dma_free_coherent(&pdev->dev, sizeof(struct shared), g->shared, g->shared_dma);

    free_netdev(netdev);
    return r;
}

static void igb_remove(struct pci_dev *pdev)
{
    struct igb *g = pci_get_drvdata(pdev);

    unregister_netdev(g->netdev);
    free_irq(pdev->irq, g);
    reset(g);
    dma_free_coherent(&pdev->dev, sizeof(struct shared), g->shared, g->shared_dma);
    free_netdev(g->netdev);
}

static const struct pci_device_id igb_ids[] = {
    {PCI_VDEVICE(INTEL, 0x10A7), .driver_data = 0}, // 82575EB copper
    {PCI_VDEVICE(INTEL, 0x10A9), .driver_data = 0}, // 82575EB fiber
    {PCI_VDEVICE(INTEL, 0x10D6), .driver_data = 0}, // 82575GB quad
    {PCI_VDEVICE(INTEL, 0x10C9), .driver_data = 1}, // 82576, QEMU's igb
    {PCI_VDEVICE(INTEL, 0x10E6), .driver_data = 1}, // 82576 fiber
    {PCI_VDEVICE(INTEL, 0x10E7), .driver_data = 1}, // 82576 SerDes
    {PCI_VDEVICE(INTEL, 0x10E8), .driver_data = 1}, // 82576 quad
    {PCI_VDEVICE(INTEL, 0x1526), .driver_data = 1}, // 82576 quad ET2
    {PCI_VDEVICE(INTEL, 0x150A), .driver_data = 1}, // 82576NS
    {PCI_VDEVICE(INTEL, 0x1518), .driver_data = 1}, // 82576NS SerDes
    {PCI_VDEVICE(INTEL, 0x150D), .driver_data = 1}, // 82576 SerDes quad
    {PCI_VDEVICE(INTEL, 0x150E), .driver_data = 2}, // 82580 copper
    {PCI_VDEVICE(INTEL, 0x150F), .driver_data = 2}, // 82580 fiber
    {PCI_VDEVICE(INTEL, 0x1510), .driver_data = 2}, // 82580 SerDes
    {PCI_VDEVICE(INTEL, 0x1511), .driver_data = 2}, // 82580 SGMII
    {PCI_VDEVICE(INTEL, 0x1516), .driver_data = 2}, // 82580 dual
    {PCI_VDEVICE(INTEL, 0x1527), .driver_data = 2}, // 82580 quad fiber
    {PCI_VDEVICE(INTEL, 0x1521), .driver_data = 3}, // I350 copper
    {PCI_VDEVICE(INTEL, 0x1522), .driver_data = 3}, // I350 fiber
    {PCI_VDEVICE(INTEL, 0x1523), .driver_data = 3}, // I350 SerDes
    {PCI_VDEVICE(INTEL, 0x1524), .driver_data = 3}, // I350 SGMII
    {PCI_VDEVICE(INTEL, 0x1533), .driver_data = 4}, // I210 copper
    {PCI_VDEVICE(INTEL, 0x1536), .driver_data = 4}, // I210 fiber
    {PCI_VDEVICE(INTEL, 0x1537), .driver_data = 4}, // I210 SerDes
    {PCI_VDEVICE(INTEL, 0x1538), .driver_data = 4}, // I210 SGMII
    {PCI_VDEVICE(INTEL, 0x157B), .driver_data = 4}, // I210 copper, flashless
    {PCI_VDEVICE(INTEL, 0x157C), .driver_data = 4}, // I210 SerDes, flashless
    {PCI_VDEVICE(INTEL, 0x1539), .driver_data = 5}, // I211
    {0},
};

MODULE_DEVICE_TABLE(pci, igb_ids);

static struct pci_driver igb_driver = {
    .name     = DRV_NAME,
    .id_table = igb_ids,
    .probe    = igb_probe,
    .remove   = igb_remove,
};

module_pci_driver(igb_driver);