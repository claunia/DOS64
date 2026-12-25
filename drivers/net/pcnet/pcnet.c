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
 * @file pcnet.c
 * @brief PCNET.SYS: AMD's PCnet-PCI family, the Am79C970A (QEMU's pcnet) to the Am79C978.
 *
 * Written from AMD's Am79C970A and Am79C973 datasheets, on DOS64's Linux driver interface (D128): Linux's pcnet32 is
 * GPL-2.0-only, so it is not ported. The chip is driven through its 16-bit I/O ports (RAP selects a CSR or BCR, RDP
 * and BDP reach it) with 32-bit software structures (SWSTYLE 2): an initialization block, and rings of 32 receive and
 * 16 transmit descriptors whose 1536-byte buffers frames are copied in and out of. The card pads short frames itself.
 * Its interrupt comes on its INTx line where ACPI routes it, else the kernel polls it (dos64k_pci_interrupt); either
 * way the handler may run between another path's write of RAP and its access of RDP, so it puts RAP back as it found
 * it.
 */

#define DRV_NAME        "pcnet"
#define DOS64_LINK_NAME "PCNET"

#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/pci.h>

#include "pcnet.h"

/// Ports, in 16-bit mode.
#define REG_APROM 0x00
#define REG_RDP   0x10
#define REG_RAP   0x12
#define REG_RESET 0x14
#define REG_BDP   0x16

#define CSR15_PROM 0x8000

#define BCR20_SSIZE32_SWSTYLE2 0x0002

#define DESC_OWN  0x80000000  ///< In the status word: the chip's.
#define DESC_ERR  0x40000000
#define DESC_STP  0x02000000
#define DESC_ENP  0x01000000
#define DESC_ONES 0x0000F000  ///< The buffer count's top bits, which must be ones.

#define RX_SLOTS 32
#define TX_SLOTS 16
#define RX_LOG2  5
#define TX_LOG2  4
#define BUFFER   1536

/** A descriptor of either ring, in the 32-bit style. */
struct desc
{
    __le32 address;
    __le32 status;  ///< Bits 31-16 the status, 15-0 the buffer's length, negated.
    __le32 misc;    ///< Receive: the frame's length, with its checksum. Transmit: error bits.
    __le32 reserved;
};

/** The initialization block, in the 32-bit style. */
struct init_block
{
    __le16 mode;
    u8     rlen;  ///< log2 of the receive ring's size, in bits 7-4.
    u8     tlen;
    u8     padr[ETH_ALEN];
    __le16 reserved;
    __le32 ladrf[2];
    __le32 rdra;
    __le32 tdra;
};

/** What the driver allocates for the card, in one piece below 4 GiB. */
struct shared
{
    struct init_block init;
    u8                pad[16 - sizeof(struct init_block) % 16];
    struct desc       rx[RX_SLOTS];
    struct desc       tx[TX_SLOTS];
    u8                rx_buffers[RX_SLOTS][BUFFER];
    u8                tx_buffers[TX_SLOTS][BUFFER];
};

struct pcnet
{
    struct pci_dev    *pdev;
    struct net_device *netdev;
    struct napi_struct napi;
    u16                port;
    struct shared     *shared;
    dma_addr_t         shared_dma;
    unsigned           rx_next, tx_next, tx_clean, tx_busy;
};

static void write_csr(struct pcnet *p, unsigned csr, u16 value)
{
    outw((u16)csr, (u16)(p->port + REG_RAP));
    outw(value, (u16)(p->port + REG_RDP));
}

static u16 read_csr(struct pcnet *p, unsigned csr)
{
    outw((u16)csr, (u16)(p->port + REG_RAP));
    return inw((u16)(p->port + REG_RDP));
}

static void write_bcr(struct pcnet *p, unsigned bcr, u16 value)
{
    outw((u16)bcr, (u16)(p->port + REG_RAP));
    outw(value, (u16)(p->port + REG_BDP));
}

static dma_addr_t dma_of(struct pcnet *p, const void *pointer)
{ return p->shared_dma + (dma_addr_t)((const u8 *)pointer - (const u8 *)p->shared); }

/** Resets the chip, which leaves it stopped and in 16-bit mode, and picks the 32-bit structures. */
static void reset(struct pcnet *p)
{
    inw((u16)(p->port + REG_RESET));
    udelay(10);
    write_bcr(p, 20, BCR20_SSIZE32_SWSTYLE2);
    write_csr(p, 0, PCNET_CSR0_STOP);
}

static void init_rings(struct pcnet *p)
{
    struct shared *s = p->shared;

    for(unsigned i = 0; i < RX_SLOTS; i++)
    {
        s->rx[i].address = cpu_to_le32((u32)dma_of(p, s->rx_buffers[i]));
        s->rx[i].misc    = 0;
        dma_wmb();
        s->rx[i].status = cpu_to_le32(DESC_OWN | DESC_ONES | ((u32)-BUFFER & 0x0FFF));
    }

    for(unsigned i = 0; i < TX_SLOTS; i++)
    {
        s->tx[i].address = cpu_to_le32((u32)dma_of(p, s->tx_buffers[i]));
        s->tx[i].status  = 0;
    }

    p->rx_next = p->tx_next = p->tx_clean = p->tx_busy = 0;
}

/** Initializes and starts the chip with the current address and receive mode. */
static int start_chip(struct pcnet *p)
{
    struct init_block *init = &p->shared->init;

    reset(p);
    init_rings(p);

    init->mode = cpu_to_le16(p->netdev->flags & IFF_PROMISC ? CSR15_PROM : 0);
    init->rlen = RX_LOG2 << 4;
    init->tlen = TX_LOG2 << 4;
    memcpy(init->padr, p->netdev->dev_addr, ETH_ALEN);

    // Every multicast group passes the hash filter: the stack sorts them out.
    init->ladrf[0] = init->ladrf[1] = ~0U;
    init->rdra                      = cpu_to_le32((u32)dma_of(p, p->shared->rx));
    init->tdra                      = cpu_to_le32((u32)dma_of(p, p->shared->tx));
    wmb();

    u32 block = (u32)dma_of(p, init);

    write_csr(p, 1, (u16)block);
    write_csr(p, 2, (u16)(block >> 16));
    write_csr(p, 4, PCNET_CSR4_SETUP);
    write_csr(p, 0, PCNET_CSR0_INIT);

    for(int i = 0; i < 1000 && !(read_csr(p, 0) & PCNET_CSR0_IDON); i++) udelay(10);

    if(!(read_csr(p, 0) & PCNET_CSR0_IDON))
    {
        dev_err(&p->pdev->dev, "the chip does not take its initialization block");
        return -EIO;
    }

    write_csr(p, 0, PCNET_CSR0_IDON | PCNET_CSR0_STRT | PCNET_CSR0_IENA);
    return 0;
}

static void reclaim_tx(struct pcnet *p)
{
    while(p->tx_busy)
    {
        u32 status = le32_to_cpu(READ_ONCE(p->shared->tx[p->tx_clean].status));

        if(status & DESC_OWN) break;

        if(status & DESC_ERR)
            p->netdev->stats.tx_errors++;
        else
        {
            p->netdev->stats.tx_packets++;
            p->netdev->stats.tx_bytes += (u16) - (s16)(status | 0xF000);
        }

        p->tx_clean = (p->tx_clean + 1) % TX_SLOTS;
        p->tx_busy--;
    }

    if(netif_queue_stopped(p->netdev) && p->tx_busy < TX_SLOTS) netif_wake_queue(p->netdev);
}

static int pcnet_poll(struct napi_struct *napi, int budget)
{
    struct pcnet *p    = container_of(napi, struct pcnet, napi);
    int           done = 0;

    reclaim_tx(p);

    while(done < budget)
    {
        struct desc *d      = &p->shared->rx[p->rx_next];
        u32          status = le32_to_cpu(READ_ONCE(d->status));

        if(status & DESC_OWN) break;

        dma_rmb();

        unsigned length = le32_to_cpu(d->misc) & 0x0FFF;  // With the checksum.

        if((status & (DESC_ERR | DESC_STP | DESC_ENP)) != (DESC_STP | DESC_ENP) || length < ETH_ZLEN + ETH_FCS_LEN ||
           length > BUFFER)
            p->netdev->stats.rx_errors++;
        else
        {
            length -= ETH_FCS_LEN;

            struct sk_buff *skb = netdev_alloc_skb_ip_align(p->netdev, length);

            if(skb)
            {
                skb_put_data(skb, p->shared->rx_buffers[p->rx_next], length);
                skb->protocol = eth_type_trans(skb, p->netdev);
                p->netdev->stats.rx_packets++;
                p->netdev->stats.rx_bytes += length;
                napi_gro_receive(napi, skb);
            }
            else
                p->netdev->stats.rx_dropped++;
        }

        d->misc = 0;
        dma_wmb();
        WRITE_ONCE(d->status, cpu_to_le32(DESC_OWN | DESC_ONES | ((u32)-BUFFER & 0x0FFF)));
        p->rx_next = (p->rx_next + 1) % RX_SLOTS;
        done++;
    }

    if(done < budget)
    {
        napi_complete_done(napi, done);
        write_csr(p, 0, PCNET_CSR0_IENA);
    }

    return done;
}

/** On the card's interrupt, or as the kernel polls it: acknowledges what CSR0 and CSR4 say and schedules the poll. */
static irqreturn_t pcnet_interrupt(int irq, void *context)
{
    struct pcnet *p = context;
    (void)irq;

    // The register another path selected, which may be about to read or write it.
    u16       rap  = inw((u16)(p->port + REG_RAP));
    u16       csr0 = read_csr(p, 0);
    pcnet_ack ack;
    bool      ours = pcnet_acknowledge(csr0, read_csr(p, 4), &ack);

    if(!ours)
    {
        outw(rap, (u16)(p->port + REG_RAP));
        return IRQ_NONE;
    }

    if(csr0 & PCNET_CSR0_MISS) p->netdev->stats.rx_missed_errors++;

    if(csr0 & PCNET_CSR0_MERR) netdev_err(p->netdev, "memory error (CSR0 %04x)", csr0);

    // Acknowledged, with interrupts off until the poll is done.
    if(ack.csr4_write) write_csr(p, 4, ack.csr4);

    write_csr(p, 0, ack.csr0);
    outw(rap, (u16)(p->port + REG_RAP));
    napi_schedule(&p->napi);
    return IRQ_HANDLED;
}

static netdev_tx_t pcnet_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct pcnet *p = netdev_priv(netdev);

    reclaim_tx(p);

    if(skb->len > BUFFER)
    {
        netdev->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }

    if(p->tx_busy == TX_SLOTS)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    unsigned     slot   = p->tx_next;
    unsigned     length = skb->len;
    struct desc *d      = &p->shared->tx[slot];

    memcpy(p->shared->tx_buffers[slot], skb->data, length);
    dev_consume_skb_any(skb);

    d->misc = 0;
    dma_wmb();
    WRITE_ONCE(d->status, cpu_to_le32(DESC_OWN | DESC_STP | DESC_ENP | DESC_ONES | ((u32)-length & 0x0FFF)));
    wmb();

    p->tx_next = (slot + 1) % TX_SLOTS;
    p->tx_busy++;
    write_csr(p, 0, PCNET_CSR0_TDMD | PCNET_CSR0_IENA);

    if(p->tx_busy == TX_SLOTS) netif_stop_queue(netdev);

    return NETDEV_TX_OK;
}

/** Promiscuous mode is in the initialization block, which the chip reads only when it starts. */
static void pcnet_set_rx_mode(struct net_device *netdev)
{
    struct pcnet *p = netdev_priv(netdev);

    if(netif_running(netdev) && start_chip(p) == 0) netif_wake_queue(netdev);
}

static int pcnet_open(struct net_device *netdev)
{
    struct pcnet *p = netdev_priv(netdev);
    int           r = start_chip(p);

    if(r) return r;

    napi_enable(&p->napi);
    netif_start_queue(netdev);
    netif_carrier_on(netdev);  // QEMU's link is always up; the chip's link status is in BCR4's LED, not used here.
    return 0;
}

static int pcnet_stop(struct net_device *netdev)
{
    struct pcnet *p = netdev_priv(netdev);

    write_csr(p, 0, PCNET_CSR0_STOP);
    netif_stop_queue(netdev);
    napi_disable(&p->napi);
    netif_carrier_off(netdev);
    return 0;
}

static const struct net_device_ops pcnet_ops = {
    .ndo_open        = pcnet_open,
    .ndo_stop        = pcnet_stop,
    .ndo_start_xmit  = pcnet_xmit,
    .ndo_set_rx_mode = pcnet_set_rx_mode,
};

/// The cards' names, for the announcement (D135), by the chip's ID in CSR88 and CSR89.
static const char *chip_name(struct pcnet *p)
{
    u32 id = ((u32)read_csr(p, 89) << 16 | read_csr(p, 88)) >> 12 & 0xFFFF;

    switch(id)
    {
        case 0x2420:
            return "AMD Am79C970 PCnet-PCI";
        case 0x2621:
            return "AMD Am79C970A PCnet-PCI II";
        case 0x2623:
            return "AMD Am79C971 PCnet-FAST";
        case 0x2624:
            return "AMD Am79C972 PCnet-FAST+";
        case 0x2625:
            return "AMD Am79C973 PCnet-FAST III";
        case 0x2626:
            return "AMD Am79C978 PCnet-Home";
        case 0x2627:
            return "AMD Am79C975 PCnet-FAST III";
        default:
            return "AMD PCnet";
    }
}

static int pcnet_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    (void)id;

    if(pci_enable_device(pdev) || !(pci_resource_flags(pdev, 0) & IORESOURCE_IO)) return -ENODEV;

    pci_set_master(pdev);

    struct net_device *netdev = alloc_etherdev(sizeof(struct pcnet));

    if(!netdev) return -ENOMEM;

    struct pcnet *p = netdev_priv(netdev);
    int           r = -ENOMEM;
    u8            mac[ETH_ALEN];

    p->pdev   = pdev;
    p->netdev = netdev;
    p->port   = (u16)pci_resource_start(pdev, 0);
    SET_NETDEV_DEV(netdev, &pdev->dev);
    pci_set_drvdata(pdev, p);

    reset(p);

    // The address PROM's first six bytes.
    for(int i = 0; i < ETH_ALEN; i++) mac[i] = inb((u16)(p->port + REG_APROM + i));

    if(is_valid_ether_addr(mac))
        eth_hw_addr_set(netdev, mac);
    else
        eth_hw_addr_random(netdev);

    p->shared = dma_alloc_coherent(&pdev->dev, sizeof(struct shared), &p->shared_dma, GFP_KERNEL);

    if(!p->shared) goto fail;

    if((r = request_irq(pdev->irq, pcnet_interrupt, IRQF_SHARED, DRV_NAME, p)) < 0) goto fail;

    netdev->netdev_ops = &pcnet_ops;
    netdev->dos64_card = chip_name(p);
    netif_napi_add(netdev, &p->napi, pcnet_poll);
    netif_carrier_off(netdev);

    if((r = register_netdev(netdev)) < 0)
    {
        free_irq(pdev->irq, p);
        goto fail;
    }

    return 0;

fail:
    if(p->shared) dma_free_coherent(&pdev->dev, sizeof(struct shared), p->shared, p->shared_dma);

    free_netdev(netdev);
    return r;
}

static void pcnet_remove(struct pci_dev *pdev)
{
    struct pcnet *p = pci_get_drvdata(pdev);

    unregister_netdev(p->netdev);
    free_irq(pdev->irq, p);
    reset(p);
    dma_free_coherent(&pdev->dev, sizeof(struct shared), p->shared, p->shared_dma);
    free_netdev(p->netdev);
}

static const struct pci_device_id pcnet_ids[] = {
    {PCI_DEVICE(0x1022, 0x2000)},  // AMD PCnet-PCI and PCnet-FAST, QEMU's pcnet
    {PCI_DEVICE(0x1022, 0x2001)},  // AMD PCnet-Home
    {0},
};

MODULE_DEVICE_TABLE(pci, pcnet_ids);

static struct pci_driver pcnet_driver = {
    .name     = DRV_NAME,
    .id_table = pcnet_ids,
    .probe    = pcnet_probe,
    .remove   = pcnet_remove,
};

module_pci_driver(pcnet_driver);