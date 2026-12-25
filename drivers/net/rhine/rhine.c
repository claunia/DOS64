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
 * @file rhine.c
 * @brief RHINE.SYS: VIA's Rhine Fast Ethernet controllers, the VT86C100A, VT6102 Rhine-II and VT6105 Rhine-III.
 *
 * Written from VIA's VT6102 datasheet, on DOS64's Linux driver interface (D128): Linux's via-rhine is GPL-2.0-only, so
 * it is not ported. Rings of 32 receive and 16 transmit descriptors linked by their next pointers, with 1536-byte
 * buffers frames are copied in and out of; the chip pads nothing, so short frames are padded here. The address is
 * the one the chip loaded from its EEPROM into PAR. The interrupt comes on the card's INTx line where ACPI routes it,
 * else the kernel polls the card (dos64k_pci_interrupt). The handler acknowledges every cause in ISR and clears IMR,
 * which takes the line down, and the poll enables the causes again when it is done; MISR's causes stay masked, as
 * reset leaves them.
 */

#define DRV_NAME        "rhine"
#define DOS64_LINK_NAME "RHINE"

#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/pci.h>

/// Registers.
#define REG_PAR   0x00
#define REG_RCR   0x06
#define REG_TCR   0x07
#define REG_CR0   0x08
#define REG_CR1   0x09
#define REG_ISR   0x0C
#define REG_IMR   0x0E
#define REG_MAR   0x10
#define REG_CRDA  0x18
#define REG_CTDA  0x1C
#define REG_MIISR 0x6D
#define REG_EECSR 0x74

#define RCR_AM   0x04
#define RCR_AB   0x08
#define RCR_PROM 0x10

#define CR0_STRT 0x02
#define CR0_STOP 0x04
#define CR0_RXON 0x08
#define CR0_TXON 0x10
#define CR0_TDMD 0x20
#define CR0_RDMD 0x40

#define CR1_FDX   0x04
#define CR1_SFRST 0x80

#define ISR_PRX    0x0001
#define ISR_PTX    0x0002
#define ISR_RXE    0x0004
#define ISR_TXE    0x0008
#define ISR_TU     0x0010
#define ISR_RU     0x0020
#define ISR_BE     0x0040
#define ISR_NORBF  0x1000
#define ISR_SRCI   0x4000
#define INTERRUPTS (ISR_PRX | ISR_PTX | ISR_RXE | ISR_TXE | ISR_RU | ISR_BE | ISR_NORBF | ISR_SRCI)

#define MIISR_LNKFL 0x02

#define EECSR_AUTOLD 0x20

/// Descriptors.
#define DESC_OWN    0x80000000
#define RDES0_RXOK  0x00008000
#define RDES0_STP   0x00000200
#define RDES0_EDP   0x00000100
#define RDES1_CHAIN 0x00008000
#define TDES0_TXERR 0x00008000
#define TDES1_FRAME 0x00E08000  ///< IC, EDP, STP and the chain bit: one buffer, one frame.

#define RX_SLOTS 32
#define TX_SLOTS 16
#define BUFFER   1536

struct desc
{
    __le32 status;
    __le32 control;
    __le32 buffer;
    __le32 next;
};

struct shared
{
    struct desc rx[RX_SLOTS];
    struct desc tx[TX_SLOTS];
    u8          rx_buffers[RX_SLOTS][BUFFER];
    u8          tx_buffers[TX_SLOTS][BUFFER];
};

struct rhine
{
    struct pci_dev    *pdev;
    struct net_device *netdev;
    struct napi_struct napi;
    void __iomem      *io;
    struct shared     *shared;
    dma_addr_t         shared_dma;
    unsigned           rx_next, tx_next, tx_clean, tx_busy;
};

static u8 r8(struct rhine *r, unsigned reg) { return ioread8((u8 __iomem *)r->io + reg); }

static u16 r16(struct rhine *r, unsigned reg) { return ioread16((u8 __iomem *)r->io + reg); }

static void w8(struct rhine *r, unsigned reg, u8 v) { iowrite8(v, (u8 __iomem *)r->io + reg); }

static void w16(struct rhine *r, unsigned reg, u16 v) { iowrite16(v, (u8 __iomem *)r->io + reg); }

static void w32(struct rhine *r, unsigned reg, u32 v) { iowrite32(v, (u8 __iomem *)r->io + reg); }

static u32 dma_of(struct rhine *r, const void *pointer)
{ return (u32)(r->shared_dma + (dma_addr_t)((const u8 *)pointer - (const u8 *)r->shared)); }

static void reset(struct rhine *r)
{
    w16(r, REG_IMR, 0);
    w8(r, REG_CR1, CR1_SFRST);

    for(int i = 0; i < 1000 && (r8(r, REG_CR1) & CR1_SFRST); i++) udelay(10);
}

static void check_link(struct rhine *r)
{
    bool up = !(r8(r, REG_MIISR) & MIISR_LNKFL);

    if(up && !netif_carrier_ok(r->netdev))
        netif_carrier_on(r->netdev);
    else if(!up && netif_carrier_ok(r->netdev))
        netif_carrier_off(r->netdev);
}

static u8 rx_control(struct rhine *r) { return RCR_AB | RCR_AM | (r->netdev->flags & IFF_PROMISC ? RCR_PROM : 0); }

static void start_chip(struct rhine *r)
{
    struct shared *s = r->shared;
    const u8      *a = r->netdev->dev_addr;

    reset(r);

    for(unsigned i = 0; i < RX_SLOTS; i++)
    {
        s->rx[i].buffer  = cpu_to_le32(dma_of(r, s->rx_buffers[i]));
        s->rx[i].control = cpu_to_le32(RDES1_CHAIN | BUFFER);
        s->rx[i].next    = cpu_to_le32(dma_of(r, &s->rx[(i + 1) % RX_SLOTS]));
        s->rx[i].status  = cpu_to_le32(DESC_OWN);
    }

    for(unsigned i = 0; i < TX_SLOTS; i++)
    {
        s->tx[i].status = 0;
        s->tx[i].buffer = cpu_to_le32(dma_of(r, s->tx_buffers[i]));
        s->tx[i].next   = cpu_to_le32(dma_of(r, &s->tx[(i + 1) % TX_SLOTS]));
    }

    r->rx_next = r->tx_next = r->tx_clean = r->tx_busy = 0;
    wmb();

    for(unsigned i = 0; i < ETH_ALEN; i++) w8(r, REG_PAR + i, a[i]);

    // Every multicast group passes the hash filter: the stack sorts them out.
    for(unsigned i = 0; i < 8; i++) w8(r, REG_MAR + i, 0xFF);

    w32(r, REG_CRDA, dma_of(r, s->rx));
    w32(r, REG_CTDA, dma_of(r, s->tx));
    w8(r, REG_RCR, rx_control(r));
    w8(r, REG_TCR, 0);
    w16(r, REG_ISR, 0xFFFF);
    w16(r, REG_IMR, INTERRUPTS);
    w8(r, REG_CR1, CR1_FDX);
    w8(r, REG_CR0, CR0_STRT | CR0_RXON | CR0_TXON);
}

static void reclaim_tx(struct rhine *r)
{
    while(r->tx_busy)
    {
        struct desc *d      = &r->shared->tx[r->tx_clean];
        u32          status = le32_to_cpu(READ_ONCE(d->status));

        if(status & DESC_OWN) break;

        if(status & TDES0_TXERR)
            r->netdev->stats.tx_errors++;
        else
        {
            r->netdev->stats.tx_packets++;
            r->netdev->stats.tx_bytes += le32_to_cpu(d->control) & 0x7FF;
        }

        r->tx_clean = (r->tx_clean + 1) % TX_SLOTS;
        r->tx_busy--;
    }

    if(netif_queue_stopped(r->netdev) && r->tx_busy < TX_SLOTS) netif_wake_queue(r->netdev);
}

static int rhine_poll(struct napi_struct *napi, int budget)
{
    struct rhine *r    = container_of(napi, struct rhine, napi);
    int           done = 0;

    reclaim_tx(r);

    while(done < budget)
    {
        struct desc *d      = &r->shared->rx[r->rx_next];
        u32          status = le32_to_cpu(READ_ONCE(d->status));

        if(status & DESC_OWN) break;

        dma_rmb();

        unsigned length = (status >> 16) & 0x7FF;  // With the checksum.

        if((status & (RDES0_RXOK | RDES0_STP | RDES0_EDP)) != (RDES0_RXOK | RDES0_STP | RDES0_EDP) ||
           length < ETH_ZLEN + ETH_FCS_LEN || length > BUFFER)
            r->netdev->stats.rx_errors++;
        else
        {
            length -= ETH_FCS_LEN;

            struct sk_buff *skb = netdev_alloc_skb_ip_align(r->netdev, length);

            if(skb)
            {
                skb_put_data(skb, r->shared->rx_buffers[r->rx_next], length);
                skb->protocol = eth_type_trans(skb, r->netdev);
                r->netdev->stats.rx_packets++;
                r->netdev->stats.rx_bytes += length;
                napi_gro_receive(napi, skb);
            }
            else
                r->netdev->stats.rx_dropped++;
        }

        d->control = cpu_to_le32(RDES1_CHAIN | BUFFER);
        dma_wmb();
        WRITE_ONCE(d->status, cpu_to_le32(DESC_OWN));
        r->rx_next = (r->rx_next + 1) % RX_SLOTS;
        done++;
    }

    // A receiver that ran out of descriptors waits for a demand.
    if(done) w8(r, REG_CR0, CR0_STRT | CR0_RXON | CR0_TXON | CR0_RDMD);

    if(done < budget)
    {
        napi_complete_done(napi, done);
        w16(r, REG_IMR, INTERRUPTS);
    }

    return done;
}

static irqreturn_t rhine_interrupt(int irq, void *context)
{
    struct rhine *r = context;
    (void)irq;

    u16 status = r16(r, REG_ISR);

    if(!status || status == 0xFFFF) return IRQ_NONE;

    w16(r, REG_ISR, status);

    if(status & ISR_SRCI) check_link(r);

    if(status & (ISR_RU | ISR_NORBF)) r->netdev->stats.rx_over_errors++;

    w16(r, REG_IMR, 0);
    napi_schedule(&r->napi);
    return IRQ_HANDLED;
}

static netdev_tx_t rhine_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct rhine *r = netdev_priv(netdev);

    reclaim_tx(r);

    if(skb->len > BUFFER)
    {
        netdev->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }

    if(r->tx_busy == TX_SLOTS)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    unsigned     slot   = r->tx_next;
    unsigned     length = skb->len < ETH_ZLEN ? ETH_ZLEN : skb->len;
    u8          *buffer = r->shared->tx_buffers[slot];
    struct desc *d      = &r->shared->tx[slot];

    memcpy(buffer, skb->data, skb->len);

    if(length > skb->len) memset(buffer + skb->len, 0, length - skb->len);

    dev_consume_skb_any(skb);
    d->control = cpu_to_le32(TDES1_FRAME | length);
    dma_wmb();
    WRITE_ONCE(d->status, cpu_to_le32(DESC_OWN));
    wmb();

    r->tx_next = (slot + 1) % TX_SLOTS;
    r->tx_busy++;
    w8(r, REG_CR0, CR0_STRT | CR0_RXON | CR0_TXON | CR0_TDMD);

    if(r->tx_busy == TX_SLOTS) netif_stop_queue(netdev);

    return NETDEV_TX_OK;
}

static void rhine_set_rx_mode(struct net_device *netdev)
{
    struct rhine *r = netdev_priv(netdev);

    if(netif_running(netdev)) w8(r, REG_RCR, rx_control(r));
}

static int rhine_open(struct net_device *netdev)
{
    struct rhine *r = netdev_priv(netdev);

    start_chip(r);
    napi_enable(&r->napi);
    netif_start_queue(netdev);
    check_link(r);
    return 0;
}

static int rhine_stop(struct net_device *netdev)
{
    struct rhine *r = netdev_priv(netdev);

    w16(r, REG_IMR, 0);
    w8(r, REG_CR0, CR0_STOP);
    netif_stop_queue(netdev);
    napi_disable(&r->napi);
    netif_carrier_off(netdev);
    return 0;
}

static const struct net_device_ops rhine_ops = {
    .ndo_open        = rhine_open,
    .ndo_stop        = rhine_stop,
    .ndo_start_xmit  = rhine_xmit,
    .ndo_set_rx_mode = rhine_set_rx_mode,
};

/// The cards' names, for the announcement (D135).
static const char *const card_names[] = {"VIA VT86C100A Rhine", "VIA VT6102 Rhine-II", "VIA VT6105 Rhine-III",
                                         "VIA VT6105M Rhine-III"};

static int rhine_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    if(pci_enable_device(pdev)) return -ENODEV;

    pci_set_master(pdev);

    struct net_device *netdev = alloc_etherdev(sizeof(struct rhine));

    if(!netdev) return -ENOMEM;

    struct rhine *r = netdev_priv(netdev);
    int           e = -ENODEV;
    u8            mac[ETH_ALEN];

    r->pdev   = pdev;
    r->netdev = netdev;
    SET_NETDEV_DEV(netdev, &pdev->dev);
    pci_set_drvdata(pdev, r);

    // The registers as ports in BAR 0, which every Rhine has.
    r->io = pci_iomap(pdev, 0, 0x80);

    if(!r->io) goto fail;

    reset(r);

    // The EEPROM's address, reloaded into PAR.
    w8(r, REG_EECSR, r8(r, REG_EECSR) | EECSR_AUTOLD);

    for(int i = 0; i < 1000 && (r8(r, REG_EECSR) & EECSR_AUTOLD); i++) udelay(10);

    for(int i = 0; i < ETH_ALEN; i++) mac[i] = r8(r, REG_PAR + (unsigned)i);

    if(is_valid_ether_addr(mac))
        eth_hw_addr_set(netdev, mac);
    else
        eth_hw_addr_random(netdev);

    e         = -ENOMEM;
    r->shared = dma_alloc_coherent(&pdev->dev, sizeof(struct shared), &r->shared_dma, GFP_KERNEL);

    if(!r->shared) goto fail;

    if((e = request_irq(pdev->irq, rhine_interrupt, IRQF_SHARED, DRV_NAME, r)) < 0) goto fail;

    netdev->netdev_ops = &rhine_ops;
    netdev->dos64_card = card_names[id->driver_data];
    netif_napi_add(netdev, &r->napi, rhine_poll);
    netif_carrier_off(netdev);

    if((e = register_netdev(netdev)) < 0)
    {
        free_irq(pdev->irq, r);
        goto fail;
    }

    return 0;

fail:
    if(r->shared) dma_free_coherent(&pdev->dev, sizeof(struct shared), r->shared, r->shared_dma);

    free_netdev(netdev);
    return e;
}

static void rhine_remove(struct pci_dev *pdev)
{
    struct rhine *r = pci_get_drvdata(pdev);

    unregister_netdev(r->netdev);
    free_irq(pdev->irq, r);
    reset(r);
    dma_free_coherent(&pdev->dev, sizeof(struct shared), r->shared, r->shared_dma);
    free_netdev(r->netdev);
}

static const struct pci_device_id rhine_ids[] = {
    {PCI_DEVICE(0x1106, 0x3043), .driver_data = 0}, // VIA VT86C100A Rhine
    {PCI_DEVICE(0x1106, 0x3065), .driver_data = 1}, // VIA VT6102 Rhine-II, LEMU's via-rhine
    {PCI_DEVICE(0x1106, 0x3106), .driver_data = 2}, // VIA VT6105 Rhine-III
    {PCI_DEVICE(0x1106, 0x3053), .driver_data = 3}, // VIA VT6105M Rhine-III
    {0},
};

MODULE_DEVICE_TABLE(pci, rhine_ids);

static struct pci_driver rhine_driver = {
    .name     = DRV_NAME,
    .id_table = rhine_ids,
    .probe    = rhine_probe,
    .remove   = rhine_remove,
};

module_pci_driver(rhine_driver);