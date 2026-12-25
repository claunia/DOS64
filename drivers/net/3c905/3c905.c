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
 * @file 3c905.c
 * @brief 3C905.SYS: 3Com's EtherLink XL PCI cards, the 3C900/3C905 Boomerang, 3C905B Cyclone and 3C905C Tornado.
 *
 * Written from 3Com's 3C90x and 3C90xB/3C90xC Network Interface Cards Technical Reference, on DOS64's Linux driver
 * interface (D128): Linux's 3c59x is GPL-2.0-only, so it is not ported. Registers 0-0Dh are in eight windows; the
 * command and status register at 0Eh and the bus master registers from 10h are not windowed, and only those are
 * touched from the interrupt. Frames move through descriptor lists the card follows by their next pointers:
 * - frames to send are put on the download list: the download engine is stalled, the frame linked after the last
 *   one, DnListPtr written when the engine has run out, and the engine unstalled;
 * - received frames are written into a ring of 32 upload descriptors, each given back once the frame is copied out;
 * both with copied 1536-byte buffers. The address is the one in the EEPROM's words 10 to 12.
 */

#define DRV_NAME        "3c905"
#define DOS64_LINK_NAME "3C905"

#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/pci.h>

#include "3c905.h"

/// Registers.
#define REG_COMMAND     0x0E  ///< Written: a command. Read: the interrupt status.
#define REG_DMA_CTRL    0x20
#define REG_DN_LIST_PTR 0x24
#define REG_DN_POLL     0x2D
#define REG_UP_LIST_PTR 0x38
#define REG_UP_POLL     0x3D

/// Windowed registers, as window << 8 | offset.
#define W0_EEPROM_COMMAND 0x0A
#define W0_EEPROM_DATA    0x0C
#define W2_STATION        0x00
#define W2_STATION_MASK   0x06
#define W3_MAX_PKT_SIZE   0x04
#define W3_MAC_CONTROL    0x06
#define W4_MEDIA_STATUS   0x0A

#define CMD(op, argument)  ((u16)((op) << 11 | (argument)))
#define CMD_TOTAL_RESET    0
#define CMD_SELECT_WINDOW  1
#define CMD_RX_DISABLE     3
#define CMD_RX_ENABLE      4
#define CMD_RX_RESET       5
#define CMD_STALL          6
#define CMD_TX_ENABLE      9
#define CMD_TX_DISABLE     10
#define CMD_TX_RESET       11
#define CMD_ACK_INTR       13
#define CMD_SET_INTR_ENB   14
#define CMD_SET_STATUS_ENB 15
#define CMD_SET_RX_FILTER  16
#define STALL_UP_UNSTALL   1
#define STALL_DOWN         2
#define STALL_DOWN_UNSTALL 3

#define FILTER_STATION   0x01
#define FILTER_MULTICAST 0x02
#define FILTER_BROADCAST 0x04
#define FILTER_PROMISC   0x08

#define DMA_DN_IN_PROG 0x00000080

#define EEPROM_READ 0x0080
#define EEPROM_BUSY 0x8000

#define MAC_FULL_DUPLEX 0x0020
#define MEDIA_LINK_BEAT 0x0800

/// Descriptors.
#define FRAG_LAST       0x80000000
#define DPD_DN_INDICATE 0x80000000
#define DPD_DN_COMPLETE 0x00010000
#define UPD_UP_COMPLETE 0x00008000
#define UPD_UP_ERROR    0x00004000
#define UPD_LENGTH      0x00001FFF

#define RX_SLOTS 32
#define TX_SLOTS 16
#define BUFFER   1536

/** A one-fragment descriptor, for either list. */
struct desc
{
    __le32 next;
    __le32 status;  ///< Download: the frame start header. Upload: the frame's status and length.
    __le32 address;
    __le32 length;  ///< The fragment's length, with FRAG_LAST.
};

struct shared
{
    struct desc rx[RX_SLOTS];
    struct desc tx[TX_SLOTS];
    u8          rx_buffers[RX_SLOTS][BUFFER];
    u8          tx_buffers[TX_SLOTS][BUFFER];
};

struct tc905
{
    struct pci_dev    *pdev;
    struct net_device *netdev;
    struct napi_struct napi;
    void __iomem      *io;
    struct shared     *shared;
    dma_addr_t         shared_dma;
    bool               polls;       ///< A Cyclone or later, whose engines poll their lists.
    u16                interrupts;  ///< The causes enabled: TC905_INTERRUPTS, less hostError once it came.
    unsigned           rx_next, tx_next, tx_clean, tx_busy;
};

static u16 r16(struct tc905 *c, unsigned reg) { return ioread16((u8 __iomem *)c->io + reg); }

static u32 r32(struct tc905 *c, unsigned reg) { return ioread32((u8 __iomem *)c->io + reg); }

static void w8(struct tc905 *c, unsigned reg, u8 v) { iowrite8(v, (u8 __iomem *)c->io + reg); }

static void w16(struct tc905 *c, unsigned reg, u16 v) { iowrite16(v, (u8 __iomem *)c->io + reg); }

static void w32(struct tc905 *c, unsigned reg, u32 v) { iowrite32(v, (u8 __iomem *)c->io + reg); }

static u32 dma_of(struct tc905 *c, const void *pointer)
{ return (u32)(c->shared_dma + (dma_addr_t)((const u8 *)pointer - (const u8 *)c->shared)); }

/** Issues a command and waits while the card says it is still busy with it. */
static void command(struct tc905 *c, u16 cmd)
{
    w16(c, REG_COMMAND, cmd);

    for(int i = 0; i < 10000 && (r16(c, REG_COMMAND) & TC905_INT_CMD_BUSY); i++) udelay(10);
}

static void window(struct tc905 *c, unsigned w) { command(c, CMD(CMD_SELECT_WINDOW, w)); }

static u16 eeprom_read(struct tc905 *c, unsigned word)
{
    window(c, 0);

    for(int i = 0; i < 1000 && (r16(c, W0_EEPROM_COMMAND) & EEPROM_BUSY); i++) udelay(10);

    w16(c, W0_EEPROM_COMMAND, (u16)(EEPROM_READ | (word & 0x3F)));

    for(int i = 0; i < 1000 && (r16(c, W0_EEPROM_COMMAND) & EEPROM_BUSY); i++) udelay(10);

    return r16(c, W0_EEPROM_DATA);
}

static void check_link(struct tc905 *c)
{
    window(c, 4);

    bool up = r16(c, W4_MEDIA_STATUS) & MEDIA_LINK_BEAT;

    if(up && !netif_carrier_ok(c->netdev))
        netif_carrier_on(c->netdev);
    else if(!up && netif_carrier_ok(c->netdev))
        netif_carrier_off(c->netdev);
}

static u16 rx_filter(struct tc905 *c)
{
    // Every multicast group passes: the stack sorts them out.
    return FILTER_STATION | FILTER_BROADCAST | FILTER_MULTICAST | (c->netdev->flags & IFF_PROMISC ? FILTER_PROMISC : 0);
}

static void rx_give(struct tc905 *c, unsigned slot)
{
    struct desc *d = &c->shared->rx[slot];

    d->address = cpu_to_le32(dma_of(c, c->shared->rx_buffers[slot]));
    d->length  = cpu_to_le32(FRAG_LAST | BUFFER);
    dma_wmb();
    WRITE_ONCE(d->status, 0);
}

static void start_chip(struct tc905 *c)
{
    struct shared *s = c->shared;
    const u8      *a = c->netdev->dev_addr;

    command(c, CMD(CMD_RX_RESET, 0));
    command(c, CMD(CMD_TX_RESET, 0));

    for(unsigned i = 0; i < RX_SLOTS; i++)
    {
        s->rx[i].next = cpu_to_le32(dma_of(c, &s->rx[(i + 1) % RX_SLOTS]));
        rx_give(c, i);
    }

    memset(s->tx, 0, sizeof(s->tx));
    c->rx_next = c->tx_next = c->tx_clean = c->tx_busy = 0;
    wmb();

    window(c, 2);

    for(unsigned i = 0; i < ETH_ALEN; i++)
    {
        w8(c, W2_STATION + i, a[i]);
        w8(c, W2_STATION_MASK + i, 0);
    }

    window(c, 3);
    w16(c, W3_MAX_PKT_SIZE, BUFFER);
    w16(c, W3_MAC_CONTROL, MAC_FULL_DUPLEX);

    w32(c, REG_UP_LIST_PTR, dma_of(c, s->rx));
    w32(c, REG_DN_LIST_PTR, 0);

    if(c->polls)
    {
        // The engines look at their lists by themselves, in units of 320 ns.
        w8(c, REG_UP_POLL, 0x20);
        w8(c, REG_DN_POLL, 0x20);
    }

    command(c, CMD(CMD_SET_RX_FILTER, rx_filter(c)));
    c->interrupts = TC905_INTERRUPTS;
    command(c, CMD(CMD_SET_STATUS_ENB, c->interrupts));
    command(c, CMD(CMD_ACK_INTR, 0x7FF));
    command(c, CMD(CMD_SET_INTR_ENB, c->interrupts));
    command(c, CMD(CMD_STALL, STALL_UP_UNSTALL));
    command(c, CMD(CMD_RX_ENABLE, 0));
    command(c, CMD(CMD_TX_ENABLE, 0));
}

static void reclaim_tx(struct tc905 *c)
{
    while(c->tx_busy)
    {
        struct desc *d = &c->shared->tx[c->tx_clean];

        if(!(le32_to_cpu(READ_ONCE(d->status)) & DPD_DN_COMPLETE)) break;

        c->netdev->stats.tx_packets++;
        c->netdev->stats.tx_bytes += le32_to_cpu(d->length) & UPD_LENGTH;
        c->tx_clean = (c->tx_clean + 1) % TX_SLOTS;
        c->tx_busy--;
    }

    if(netif_queue_stopped(c->netdev) && c->tx_busy < TX_SLOTS - 1) netif_wake_queue(c->netdev);
}

static int tc905_poll(struct napi_struct *napi, int budget)
{
    struct tc905 *c      = container_of(napi, struct tc905, napi);
    int           done   = 0;
    u16           status = r16(c, REG_COMMAND);

    command(c, CMD(CMD_ACK_INTR, status & TC905_INT_ACK));

    // hostError is not acknowledged: only a reset clears it, and the interrupt line would stay up. It is taken out of
    // the status and interrupt enables, until the card is opened again.
    u16 enables = tc905_enables_after(status, c->interrupts);

    if(enables != c->interrupts)
    {
        netdev_err(c->netdev, "host error (status %04x)", status);
        c->interrupts = enables;
        command(c, CMD(CMD_SET_STATUS_ENB, c->interrupts));
    }

    if(status & TC905_INT_LINK_EVENT) check_link(c);

    reclaim_tx(c);

    while(done < budget)
    {
        struct desc *d      = &c->shared->rx[c->rx_next];
        u32          upd    = le32_to_cpu(READ_ONCE(d->status));
        unsigned     length = upd & UPD_LENGTH;

        if(!(upd & UPD_UP_COMPLETE)) break;

        dma_rmb();

        if((upd & UPD_UP_ERROR) || length < ETH_HLEN || length > BUFFER)
            c->netdev->stats.rx_errors++;
        else
        {
            struct sk_buff *skb = netdev_alloc_skb_ip_align(c->netdev, length);

            if(skb)
            {
                skb_put_data(skb, c->shared->rx_buffers[c->rx_next], length);
                skb->protocol = eth_type_trans(skb, c->netdev);
                c->netdev->stats.rx_packets++;
                c->netdev->stats.rx_bytes += length;
                napi_gro_receive(napi, skb);
            }
            else
                c->netdev->stats.rx_dropped++;
        }

        rx_give(c, c->rx_next);
        c->rx_next = (c->rx_next + 1) % RX_SLOTS;
        done++;
    }

    // An upload engine that ran out of descriptors stalls until told to go on.
    if(done) command(c, CMD(CMD_STALL, STALL_UP_UNSTALL));

    if(done < budget)
    {
        napi_complete_done(napi, done);
        command(c, CMD(CMD_SET_INTR_ENB, c->interrupts));
    }

    return done;
}

static irqreturn_t tc905_interrupt(int irq, void *context)
{
    struct tc905 *c = context;
    (void)irq;

    u16 status = r16(c, REG_COMMAND);

    if(!(status & TC905_INT_LATCH) || status == 0xFFFF) return IRQ_NONE;

    w16(c, REG_COMMAND, CMD(CMD_SET_INTR_ENB, 0));
    napi_schedule(&c->napi);
    return IRQ_HANDLED;
}

static netdev_tx_t tc905_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct tc905 *c = netdev_priv(netdev);

    reclaim_tx(c);

    if(skb->len > BUFFER)
    {
        netdev->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }

    // One slot stays free, so that the last descriptor sent is never one being filled.
    if(c->tx_busy >= TX_SLOTS - 1)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    unsigned     slot   = c->tx_next;
    unsigned     length = skb->len < ETH_ZLEN ? ETH_ZLEN : skb->len;
    u8          *buffer = c->shared->tx_buffers[slot];
    struct desc *d      = &c->shared->tx[slot];
    struct desc *prev   = &c->shared->tx[(slot + TX_SLOTS - 1) % TX_SLOTS];

    memcpy(buffer, skb->data, skb->len);

    if(length > skb->len) memset(buffer + skb->len, 0, length - skb->len);

    dev_consume_skb_any(skb);

    d->next    = 0;
    d->address = cpu_to_le32(dma_of(c, buffer));
    d->length  = cpu_to_le32(FRAG_LAST | length);
    d->status  = cpu_to_le32(DPD_DN_INDICATE | length);
    wmb();

    // Linked after the last frame with the engine stalled; written to DnListPtr when it has run out.
    command(c, CMD(CMD_STALL, STALL_DOWN));

    for(int i = 0; i < 1000 && (r32(c, REG_DMA_CTRL) & DMA_DN_IN_PROG); i++) udelay(1);

    if(c->tx_busy) prev->next = cpu_to_le32(dma_of(c, d));

    wmb();

    if(!r32(c, REG_DN_LIST_PTR)) w32(c, REG_DN_LIST_PTR, dma_of(c, d));

    command(c, CMD(CMD_STALL, STALL_DOWN_UNSTALL));

    c->tx_next = (slot + 1) % TX_SLOTS;
    c->tx_busy++;

    if(c->tx_busy >= TX_SLOTS - 1) netif_stop_queue(netdev);

    return NETDEV_TX_OK;
}

static void tc905_set_rx_mode(struct net_device *netdev)
{
    struct tc905 *c = netdev_priv(netdev);

    if(netif_running(netdev)) command(c, CMD(CMD_SET_RX_FILTER, rx_filter(c)));
}

static int tc905_open(struct net_device *netdev)
{
    struct tc905 *c = netdev_priv(netdev);

    start_chip(c);
    napi_enable(&c->napi);
    netif_start_queue(netdev);
    check_link(c);
    return 0;
}

static int tc905_stop(struct net_device *netdev)
{
    struct tc905 *c = netdev_priv(netdev);

    command(c, CMD(CMD_SET_INTR_ENB, 0));
    command(c, CMD(CMD_RX_DISABLE, 0));
    command(c, CMD(CMD_TX_DISABLE, 0));
    netif_stop_queue(netdev);
    napi_disable(&c->napi);
    netif_carrier_off(netdev);
    return 0;
}

static const struct net_device_ops tc905_ops = {
    .ndo_open        = tc905_open,
    .ndo_stop        = tc905_stop,
    .ndo_start_xmit  = tc905_xmit,
    .ndo_set_rx_mode = tc905_set_rx_mode,
};

/// The cards' names, for the announcement (D135).
static const char *const card_names[] = {"3Com 3C900/3C905 Boomerang", "3Com 3C900B/3C905B Cyclone",
                                         "3Com 3C905C Tornado",        "3Com 3C920 Tornado",
                                         "3Com 3C980 Cyclone",         "3Com 3CSOHO100 Hurricane"};

static int tc905_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    if(pci_enable_device(pdev) || !(pci_resource_flags(pdev, 0) & IORESOURCE_IO)) return -ENODEV;

    pci_set_master(pdev);

    struct net_device *netdev = alloc_etherdev(sizeof(struct tc905));

    if(!netdev) return -ENOMEM;

    struct tc905 *c = netdev_priv(netdev);
    int           r = -ENODEV;
    u8            mac[ETH_ALEN];

    c->pdev   = pdev;
    c->netdev = netdev;
    c->polls  = id->driver_data != 0;
    SET_NETDEV_DEV(netdev, &pdev->dev);
    pci_set_drvdata(pdev, c);

    c->io = pci_iomap(pdev, 0, 0x80);

    if(!c->io) goto fail;

    command(c, CMD(CMD_TOTAL_RESET, 0));
    mdelay(10);

    // The node address, in big-endian words.
    for(unsigned i = 0; i < 3; i++)
    {
        u16 word = eeprom_read(c, 10 + i);

        mac[2 * i]     = (u8)(word >> 8);
        mac[2 * i + 1] = (u8)word;
    }

    if(is_valid_ether_addr(mac))
        eth_hw_addr_set(netdev, mac);
    else
        eth_hw_addr_random(netdev);

    r         = -ENOMEM;
    c->shared = dma_alloc_coherent(&pdev->dev, sizeof(struct shared), &c->shared_dma, GFP_KERNEL);

    if(!c->shared) goto fail;

    if((r = request_irq(pdev->irq, tc905_interrupt, IRQF_SHARED, DRV_NAME, c)) < 0) goto fail;

    netdev->netdev_ops = &tc905_ops;
    netdev->dos64_card = card_names[id->driver_data];
    netif_napi_add(netdev, &c->napi, tc905_poll);
    netif_carrier_off(netdev);

    if((r = register_netdev(netdev)) < 0)
    {
        free_irq(pdev->irq, c);
        goto fail;
    }

    return 0;

fail:
    if(c->shared) dma_free_coherent(&pdev->dev, sizeof(struct shared), c->shared, c->shared_dma);

    free_netdev(netdev);
    return r;
}

static void tc905_remove(struct pci_dev *pdev)
{
    struct tc905 *c = pci_get_drvdata(pdev);

    unregister_netdev(c->netdev);
    free_irq(pdev->irq, c);
    command(c, CMD(CMD_TOTAL_RESET, 0));
    dma_free_coherent(&pdev->dev, sizeof(struct shared), c->shared, c->shared_dma);
    free_netdev(c->netdev);
}

static const struct pci_device_id tc905_ids[] = {
    {PCI_DEVICE(0x10B7, 0x9000), .driver_data = 0}, // 3C900-TPO Boomerang
    {PCI_DEVICE(0x10B7, 0x9001), .driver_data = 0}, // 3C900-COMBO
    {PCI_DEVICE(0x10B7, 0x9050), .driver_data = 0}, // 3C905-TX
    {PCI_DEVICE(0x10B7, 0x9051), .driver_data = 0}, // 3C905-T4
    {PCI_DEVICE(0x10B7, 0x9004), .driver_data = 1}, // 3C900B-TPO Cyclone
    {PCI_DEVICE(0x10B7, 0x9005), .driver_data = 1}, // 3C900B-COMBO
    {PCI_DEVICE(0x10B7, 0x9006), .driver_data = 1}, // 3C900B-TPC
    {PCI_DEVICE(0x10B7, 0x9055), .driver_data = 1}, // 3C905B-TX
    {PCI_DEVICE(0x10B7, 0x9056), .driver_data = 1}, // 3C905B-T4
    {PCI_DEVICE(0x10B7, 0x9058), .driver_data = 1}, // 3C905B-COMBO
    {PCI_DEVICE(0x10B7, 0x905A), .driver_data = 1}, // 3C905B-FX
    {PCI_DEVICE(0x10B7, 0x9200), .driver_data = 2}, // 3C905C-TX, LEMU's 3c905c
    {PCI_DEVICE(0x10B7, 0x9201), .driver_data = 3}, // 3C920B-EMB
    {PCI_DEVICE(0x10B7, 0x9202), .driver_data = 3}, // 3C920B-EMB-WNM
    {PCI_DEVICE(0x10B7, 0x9800), .driver_data = 4}, // 3C980-TX
    {PCI_DEVICE(0x10B7, 0x9805), .driver_data = 4}, // 3C980C-TXM
    {PCI_DEVICE(0x10B7, 0x7646), .driver_data = 5}, // 3CSOHO100-TX
    {0},
};

MODULE_DEVICE_TABLE(pci, tc905_ids);

static struct pci_driver tc905_driver = {
    .name     = DRV_NAME,
    .id_table = tc905_ids,
    .probe    = tc905_probe,
    .remove   = tc905_remove,
};

module_pci_driver(tc905_driver);