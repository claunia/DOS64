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
 * @file rtl8139.c
 * @brief RTL8139.SYS: Realtek's RTL8139 Fast Ethernet cards, and their clones.
 *
 * Written from Realtek's RTL8139 datasheet, on DOS64's Linux driver interface (D128). Frames are received into one
 * ring of 8 KiB, which the card writes past its end (WRAP) so that a frame is never split, and sent through the four
 * transmit buffers the card has, which frames are copied into: they must be 32-bit aligned and below 4 GiB, and
 * DOS64's socket buffers are page-aligned already. The card is driven through its I/O ports or its memory BAR.
 */

#define DRV_NAME        "rtl8139"
#define DOS64_LINK_NAME "RTL8139"

#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/pci.h>

/// Registers.

#define REG_IDR0    0x00
#define REG_MAR0    0x08
#define REG_TSD0    0x10  ///< Four, 4 bytes apart.
#define REG_TSAD0   0x20
#define REG_RBSTART 0x30
#define REG_CR      0x37
#define REG_CAPR    0x38
#define REG_CBR     0x3A
#define REG_IMR     0x3C
#define REG_ISR     0x3E
#define REG_TCR     0x40
#define REG_RCR     0x44
#define REG_MPC     0x4C
#define REG_9346CR  0x50
#define REG_CONFIG1 0x52
#define REG_MSR     0x58

#define CR_BUFE BIT(0)
#define CR_TE   BIT(2)
#define CR_RE   BIT(3)
#define CR_RST  BIT(4)

#define INT_ROK     BIT(0)
#define INT_RER     BIT(1)
#define INT_TOK     BIT(2)
#define INT_TER     BIT(3)
#define INT_RXOVW   BIT(4)
#define INT_LINKCHG BIT(5)
#define INT_FOVW    BIT(6)
#define INTERRUPTS  (INT_ROK | INT_RER | INT_TOK | INT_TER | INT_RXOVW | INT_LINKCHG | INT_FOVW)

#define RCR_AAP             BIT(0)
#define RCR_APM             BIT(1)
#define RCR_AM              BIT(2)
#define RCR_AB              BIT(3)
#define RCR_WRAP            BIT(7)
#define RCR_MXDMA_UNLIMITED (7U << 8)
#define RCR_RXFTH_NONE      (7U << 13)  ///< A frame is moved once it is all in the FIFO.

#define TCR_MXDMA_2048 (7U << 8)
#define TCR_IFG_NORMAL (3U << 24)

#define TSD_OWN  BIT(13)  ///< The card has moved the frame out of memory.
#define TSD_TUN  BIT(14)
#define TSD_TOK  BIT(15)
#define TSD_TABT BIT(30)

#define RX_STATUS_ROK BIT(0)

#define MSR_LINKB BIT(2)  ///< Set while the link is down.

#define RX_RING  8192
#define RX_SPACE (RX_RING + 16 + ETH_FRAME_LEN + ETH_FCS_LEN)  ///< What WRAP writes past the end.
#define TX_SLOTS 4
#define TX_BUF   1536

struct rtl8139
{
    struct pci_dev    *pdev;
    struct net_device *netdev;
    struct napi_struct napi;
    void __iomem      *io;

    u8        *rx;
    dma_addr_t rx_dma;
    unsigned   rx_offset;  ///< Where the next frame starts in the ring.

    u8        *tx[TX_SLOTS];
    dma_addr_t tx_dma[TX_SLOTS];
    unsigned   tx_length[TX_SLOTS];
    unsigned   tx_next, tx_clean, tx_busy;
};

static u8 r8(struct rtl8139 *t, unsigned reg) { return ioread8((u8 __iomem *)t->io + reg); }

static u16 r16(struct rtl8139 *t, unsigned reg) { return ioread16((u8 __iomem *)t->io + reg); }

static u32 r32(struct rtl8139 *t, unsigned reg) { return ioread32((u8 __iomem *)t->io + reg); }

static void w8(struct rtl8139 *t, unsigned reg, u8 v) { iowrite8(v, (u8 __iomem *)t->io + reg); }

static void w16(struct rtl8139 *t, unsigned reg, u16 v) { iowrite16(v, (u8 __iomem *)t->io + reg); }

static void w32(struct rtl8139 *t, unsigned reg, u32 v) { iowrite32(v, (u8 __iomem *)t->io + reg); }

static void check_link(struct rtl8139 *t)
{
    bool up = !(r8(t, REG_MSR) & MSR_LINKB);

    if(up && !netif_carrier_ok(t->netdev))
        netif_carrier_on(t->netdev);
    else if(!up && netif_carrier_ok(t->netdev))
        netif_carrier_off(t->netdev);
}

static void reclaim_tx(struct rtl8139 *t)
{
    while(t->tx_busy)
    {
        u32 status = r32(t, REG_TSD0 + 4 * t->tx_clean);

        if(!(status & (TSD_TOK | TSD_TUN | TSD_TABT))) break;

        if(status & TSD_TOK)
        {
            t->netdev->stats.tx_packets++;
            t->netdev->stats.tx_bytes += t->tx_length[t->tx_clean];
        }
        else
            t->netdev->stats.tx_errors++;

        t->tx_clean = (t->tx_clean + 1) % TX_SLOTS;
        t->tx_busy--;
    }

    if(netif_queue_stopped(t->netdev) && t->tx_busy < TX_SLOTS) netif_wake_queue(t->netdev);
}

/** Starts the receiver again after an overflow or a bad header, as the datasheet asks. */
static void restart_rx(struct rtl8139 *t)
{
    w8(t, REG_CR, CR_TE);
    t->rx_offset = 0;
    w32(t, REG_RBSTART, (u32)t->rx_dma);
    w8(t, REG_CR, CR_RE | CR_TE);
    w32(t, REG_RCR, r32(t, REG_RCR));
    w16(t, REG_CAPR, (u16)(t->rx_offset - 16));
}

static int rtl8139_poll(struct napi_struct *napi, int budget)
{
    struct rtl8139 *t    = container_of(napi, struct rtl8139, napi);
    int             done = 0;

    reclaim_tx(t);

    while(done < budget && !(r8(t, REG_CR) & CR_BUFE))
    {
        rmb();

        u8 *header = t->rx + t->rx_offset;
        u16 status = (u16)(header[0] | header[1] << 8);
        u16 length = (u16)(header[2] | header[3] << 8);  // With the 4-byte checksum.

        if(!(status & RX_STATUS_ROK) || length < ETH_ZLEN || length > ETH_FRAME_LEN + ETH_FCS_LEN)
        {
            t->netdev->stats.rx_errors++;
            restart_rx(t);
            break;
        }

        struct sk_buff *skb = netdev_alloc_skb_ip_align(t->netdev, length - ETH_FCS_LEN);

        if(skb)
        {
            skb_put_data(skb, header + 4, length - ETH_FCS_LEN);
            skb->protocol = eth_type_trans(skb, t->netdev);
            t->netdev->stats.rx_packets++;
            t->netdev->stats.rx_bytes += length - ETH_FCS_LEN;
            napi_gro_receive(napi, skb);
        }
        else
            t->netdev->stats.rx_dropped++;

        done++;

        // The next frame starts 32-bit aligned; CAPR trails it by 16, as the card's pointers do.
        t->rx_offset = (t->rx_offset + length + 4 + 3) & ~3U;
        t->rx_offset %= RX_RING;
        w16(t, REG_CAPR, (u16)(t->rx_offset - 16));
    }

    if(done < budget)
    {
        napi_complete_done(napi, done);
        w16(t, REG_IMR, INTERRUPTS);
    }

    return done;
}

static irqreturn_t rtl8139_interrupt(int irq, void *context)
{
    struct rtl8139 *t = context;
    (void)irq;

    u16 status = r16(t, REG_ISR);

    if(!status || status == 0xFFFF) return IRQ_NONE;

    w16(t, REG_ISR, status);

    if(status & INT_LINKCHG) check_link(t);

    if(status & (INT_RXOVW | INT_FOVW)) t->netdev->stats.rx_over_errors++;

    w16(t, REG_IMR, 0);
    napi_schedule(&t->napi);
    return IRQ_HANDLED;
}

static netdev_tx_t rtl8139_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct rtl8139 *t = netdev_priv(netdev);

    reclaim_tx(t);

    if(t->tx_busy == TX_SLOTS || skb->len > TX_BUF)
    {
        if(skb->len > TX_BUF)
        {
            netdev->stats.tx_dropped++;
            dev_kfree_skb_any(skb);
            return NETDEV_TX_OK;
        }

        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    unsigned slot   = t->tx_next;
    unsigned length = skb->len < ETH_ZLEN ? ETH_ZLEN : skb->len;

    memcpy(t->tx[slot], skb->data, skb->len);

    if(length > skb->len) memset(t->tx[slot] + skb->len, 0, length - skb->len);

    dev_consume_skb_any(skb);
    t->tx_length[slot] = length;
    t->tx_next         = (slot + 1) % TX_SLOTS;
    t->tx_busy++;
    wmb();

    // Writing the size with OWN clear hands the buffer to the card.
    w32(t, REG_TSD0 + 4 * slot, length);

    if(t->tx_busy == TX_SLOTS) netif_stop_queue(netdev);

    return NETDEV_TX_OK;
}

static void rtl8139_set_rx_mode(struct net_device *netdev)
{
    struct rtl8139 *t   = netdev_priv(netdev);
    u32             rcr = RCR_APM | RCR_AB | RCR_WRAP | RCR_MXDMA_UNLIMITED | RCR_RXFTH_NONE;

    // Every multicast group passes the hash filter: the stack sorts them out.
    if(netdev->flags & IFF_PROMISC) rcr |= RCR_AAP;

    rcr |= RCR_AM;
    w32(t, REG_MAR0, ~0U);
    w32(t, REG_MAR0 + 4, ~0U);
    w32(t, REG_RCR, rcr);

    // Some cards, QEMU's among them, start the ring over when RCR is written: so does the driver, losing what waits.
    if(netif_running(netdev)) restart_rx(t);
}

static int rtl8139_set_mac(struct net_device *netdev, void *pointer)
{
    struct rtl8139  *t       = netdev_priv(netdev);
    struct sockaddr *address = pointer;

    if(!is_valid_ether_addr((const u8 *)address->sa_data)) return -EINVAL;

    eth_hw_addr_set(netdev, (const u8 *)address->sa_data);

    // The address registers are written in 32-bit pieces, with the configuration unlocked.
    w8(t, REG_9346CR, 0xC0);
    w32(t, REG_IDR0,
        (u32)netdev->dev_addr[0] | (u32)netdev->dev_addr[1] << 8 | (u32)netdev->dev_addr[2] << 16 |
            (u32)netdev->dev_addr[3] << 24);
    w32(t, REG_IDR0 + 4, (u32)netdev->dev_addr[4] | (u32)netdev->dev_addr[5] << 8);
    w8(t, REG_9346CR, 0);
    return 0;
}

static void reset(struct rtl8139 *t)
{
    w8(t, REG_CR, CR_RST);

    for(int i = 0; i < 1000 && (r8(t, REG_CR) & CR_RST); i++) udelay(10);
}

static int rtl8139_open(struct net_device *netdev)
{
    struct rtl8139 *t = netdev_priv(netdev);

    reset(t);
    t->rx_offset = 0;
    t->tx_next = t->tx_clean = t->tx_busy = 0;

    w32(t, REG_RBSTART, (u32)t->rx_dma);

    for(unsigned i = 0; i < TX_SLOTS; i++) w32(t, REG_TSAD0 + 4 * i, (u32)t->tx_dma[i]);

    w8(t, REG_CR, CR_RE | CR_TE);
    w32(t, REG_TCR, TCR_MXDMA_2048 | TCR_IFG_NORMAL);
    rtl8139_set_rx_mode(netdev);
    w32(t, REG_MPC, 0);
    w16(t, REG_CAPR, (u16)(0 - 16));

    napi_enable(&t->napi);
    netif_start_queue(netdev);
    check_link(t);
    w16(t, REG_ISR, 0xFFFF);
    w16(t, REG_IMR, INTERRUPTS);
    return 0;
}

static int rtl8139_stop(struct net_device *netdev)
{
    struct rtl8139 *t = netdev_priv(netdev);

    w16(t, REG_IMR, 0);
    w8(t, REG_CR, 0);
    netif_stop_queue(netdev);
    napi_disable(&t->napi);
    return 0;
}

static const struct net_device_ops rtl8139_ops = {
    .ndo_open            = rtl8139_open,
    .ndo_stop            = rtl8139_stop,
    .ndo_start_xmit      = rtl8139_xmit,
    .ndo_set_rx_mode     = rtl8139_set_rx_mode,
    .ndo_set_mac_address = rtl8139_set_mac,
};

static void free_buffers(struct rtl8139 *t)
{
    struct device *dev = &t->pdev->dev;

    if(t->rx) dma_free_coherent(dev, RX_SPACE, t->rx, t->rx_dma);

    for(unsigned i = 0; i < TX_SLOTS; i++)
        if(t->tx[i]) dma_free_coherent(dev, TX_BUF, t->tx[i], t->tx_dma[i]);
}

/// The cards' names, for the announcement (D135).
static const char *const card_names[] = {
    "Realtek RTL8139",
    "Realtek RTL8139B (CardBus)",
    "Accton SMC1211TX",
    "Delta Electronics",
    "Addtron",
    "D-Link DFE-538TX",
    "D-Link DFE-690TXD",
    "AboCom FE2000VX",
    "Allied Telesyn 8139",
    "Planex FNW-3603-TX",
    "Planex FNW-3800-TX",
    "Sega Dreamcast broadband adapter",
    "Edimax EP-4103DL CardBus",
    "SpeedStream 1012",
    "LevelOne FPC-0106TX",
    "Northern Telecom",
    "Peppercon AG ROL-F",
    "Compaq HNE-300",
};

static int rtl8139_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    struct net_device *netdev = alloc_etherdev(sizeof(struct rtl8139));

    if(!netdev) return -ENOMEM;

    struct rtl8139 *t = netdev_priv(netdev);
    int             r = -ENODEV;
    u8              mac[ETH_ALEN];

    t->pdev   = pdev;
    t->netdev = netdev;
    SET_NETDEV_DEV(netdev, &pdev->dev);
    pci_set_drvdata(pdev, t);

    if(pci_enable_device(pdev)) goto fail;

    pci_set_master(pdev);

    // The ports in BAR 0, or the same registers in memory in BAR 1.
    t->io = pci_resource_flags(pdev, 0) & IORESOURCE_IO ? pci_iomap(pdev, 0, 0x100) : pci_iomap(pdev, 1, 0x100);

    if(!t->io) goto fail;

    // Out of low power, then reset.
    w8(t, REG_CONFIG1, 0);
    reset(t);

    if(r8(t, REG_CR) & CR_RST)
    {
        dev_err(&pdev->dev, "the card does not come out of reset");
        goto fail;
    }

    t->rx = dma_alloc_coherent(&pdev->dev, RX_SPACE, &t->rx_dma, GFP_KERNEL);

    for(unsigned i = 0; i < TX_SLOTS; i++) t->tx[i] = dma_alloc_coherent(&pdev->dev, TX_BUF, &t->tx_dma[i], GFP_KERNEL);

    if(!t->rx || !t->tx[0] || !t->tx[1] || !t->tx[2] || !t->tx[3])
    {
        r = -ENOMEM;
        goto fail;
    }

    for(int i = 0; i < ETH_ALEN; i++) mac[i] = r8(t, REG_IDR0 + (unsigned)i);

    if(is_valid_ether_addr(mac))
        eth_hw_addr_set(netdev, mac);
    else
        eth_hw_addr_random(netdev);

    if((r = request_irq(pdev->irq, rtl8139_interrupt, IRQF_SHARED, DRV_NAME, t)) < 0) goto fail;

    netdev->netdev_ops = &rtl8139_ops;
    netif_napi_add(netdev, &t->napi, rtl8139_poll);
    netif_carrier_off(netdev);

    netdev->dos64_card = card_names[id->driver_data];

    if((r = register_netdev(netdev)) < 0)
    {
        free_irq(pdev->irq, t);
        goto fail;
    }

    dev_info(&pdev->dev, "Realtek %04x:%04x card %s", pdev->vendor, pdev->device, netdev->name);
    return 0;

fail:
    free_buffers(t);
    free_netdev(netdev);
    return r;
}

static void rtl8139_remove(struct pci_dev *pdev)
{
    struct rtl8139 *t = pci_get_drvdata(pdev);

    unregister_netdev(t->netdev);
    free_irq(pdev->irq, t);
    reset(t);
    free_buffers(t);
    free_netdev(t->netdev);
}

static const struct pci_device_id rtl8139_ids[] = {
    {PCI_DEVICE(0x10EC, 0x8139), .driver_data = 0}, // Realtek RTL8139, and QEMU's rtl8139
    {PCI_DEVICE(0x10EC, 0x8138), .driver_data = 1}, // Realtek RTL8139B (CardBus)
    {PCI_DEVICE(0x1113, 0x1211), .driver_data = 2}, // Accton SMC1211TX
    {PCI_DEVICE(0x1500, 0x1360), .driver_data = 3}, // Delta Electronics
    {PCI_DEVICE(0x4033, 0x1360), .driver_data = 4}, // Addtron
    {PCI_DEVICE(0x1186, 0x1300), .driver_data = 5}, // D-Link DFE-538TX
    {PCI_DEVICE(0x1186, 0x1340), .driver_data = 6}, // D-Link DFE-690TXD
    {PCI_DEVICE(0x13D1, 0xAB06), .driver_data = 7}, // AboCom FE2000VX
    {PCI_DEVICE(0x1259, 0xA117), .driver_data = 8}, // Allied Telesyn 8139
    {PCI_DEVICE(0x1259, 0xA11E), .driver_data = 8},
    {PCI_DEVICE(0x14EA, 0xAB06), .driver_data = 9}, // Planex FNW-3603-TX
    {PCI_DEVICE(0x14EA, 0xAB07), .driver_data = 10}, // Planex FNW-3800-TX
    {PCI_DEVICE(0x11DB, 0x1234), .driver_data = 11}, // Sega Dreamcast broadband adapter
    {PCI_DEVICE(0x1432, 0x9130), .driver_data = 12}, // Edimax EP-4103DL CardBus
    {PCI_DEVICE(0x02AC, 0x1012), .driver_data = 13}, // SpeedStream 1012
    {PCI_DEVICE(0x018A, 0x0106), .driver_data = 14}, // LevelOne FPC-0106TX
    {PCI_DEVICE(0x126C, 0x1211), .driver_data = 15}, // Northern Telecom
    {PCI_DEVICE(0x1743, 0x8139), .driver_data = 16}, // Peppercon AG ROL-F
    {PCI_DEVICE(0x021B, 0x8139), .driver_data = 17}, // Compaq HNE-300
    {0},
};

MODULE_DEVICE_TABLE(pci, rtl8139_ids);

static struct pci_driver rtl8139_driver = {
    .name     = DRV_NAME,
    .id_table = rtl8139_ids,
    .probe    = rtl8139_probe,
    .remove   = rtl8139_remove,
};

module_pci_driver(rtl8139_driver);