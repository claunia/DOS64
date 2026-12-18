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
 * @file e1000.c
 * @brief E1000.SYS and E1000E.SYS: Intel's gigabit Ethernet cards, the 8254x PCI ones and the 8257x PCIe ones.
 *
 * Written from Intel's 8254x and 82574 software developer's manuals, on DOS64's Linux driver interface (D128): Linux's
 * e1000 and e1000e are GPL-2.0-only, so they are not ported. One receive and one transmit ring of legacy descriptors,
 * 2 KiB buffers, no offloads. Built twice: E1000.SYS for the PCI cards (QEMU's e1000, the 82540EM), and with E1000E
 * defined E1000E.SYS for the PCI Express ones (QEMU's e1000e, the 82574L), which use the same registers here; with
 * MSI-X the 82574's causes are all sent to vector 0.
 */

#ifdef E1000E
#define DRV_NAME        "e1000e"
#define DOS64_LINK_NAME "E1000E"
#else
#define DRV_NAME        "e1000"
#define DOS64_LINK_NAME "E1000"
#endif

#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/pci.h>

/// Registers.

#define REG_CTRL   0x0000
#define REG_STATUS 0x0008
#define REG_EECD   0x0010
#define REG_EERD   0x0014
#define REG_ICR    0x00C0
#define REG_ITR    0x00C4
#define REG_IMS    0x00D0
#define REG_IMC    0x00D8
#define REG_IVAR   0x00E4  ///< 82574: which MSI-X vector each cause uses.
#define REG_RCTL   0x0100
#define REG_TCTL   0x0400
#define REG_TIPG   0x0410
#define REG_RDBAL  0x2800
#define REG_RDBAH  0x2804
#define REG_RDLEN  0x2808
#define REG_RDH    0x2810
#define REG_RDT    0x2818
#define REG_RDTR   0x2820
#define REG_TDBAL  0x3800
#define REG_TDBAH  0x3804
#define REG_TDLEN  0x3808
#define REG_TDH    0x3810
#define REG_TDT    0x3818
#define REG_MTA    0x5200
#define REG_RAL0   0x5400
#define REG_RAH0   0x5404

#define CTRL_ASDE BIT(5)
#define CTRL_SLU  BIT(6)
#define CTRL_RST  BIT(26)

#define STATUS_LU BIT(1)

#define EERD_START        BIT(0)
#define EERD_DONE         BIT(4)  ///< 8254x; the 82574's is bit 1.
#define EERD_ADDR_SHIFT   8       ///< 8254x; the 82574's is 2.
#define EERD_DONE_E       BIT(1)
#define EERD_ADDR_SHIFT_E 2

#define ICR_TXDW        BIT(0)
#define ICR_LSC         BIT(2)
#define ICR_RXDMT0      BIT(4)
#define ICR_RXO         BIT(6)
#define ICR_RXT0        BIT(7)
#define ICR_RXQ0        BIT(20)  ///< 82574 with MSI-X: the causes its IVAR sends to vectors.
#define ICR_TXQ0        BIT(22)
#define ICR_OTHER       BIT(24)
#define INTERRUPTS      (ICR_TXDW | ICR_LSC | ICR_RXDMT0 | ICR_RXO | ICR_RXT0)
#define INTERRUPTS_MSIX (INTERRUPTS | ICR_RXQ0 | ICR_TXQ0 | ICR_OTHER)

#define RCTL_EN    BIT(1)
#define RCTL_UPE   BIT(3)
#define RCTL_MPE   BIT(4)
#define RCTL_BAM   BIT(15)
#define RCTL_SECRC BIT(26)  ///< The card strips the Ethernet checksum. BSIZE 00 is 2048 bytes.

#define TCTL_EN   BIT(1)
#define TCTL_PSP  BIT(3)
#define TCTL_CT   (0x0FU << 4)
#define TCTL_COLD (0x40U << 12)  ///< Full duplex.

#define TIPG_COPPER (10U | 8U << 10 | 6U << 20)

#define RAH_AV BIT(31)

/// Legacy descriptors.

struct rx_desc
{
    __le64 address;
    __le16 length;
    __le16 checksum;
    u8     status;
    u8     errors;
    __le16 special;
};

struct tx_desc
{
    __le64 address;
    __le16 length;
    u8     cso;
    u8     command;
    u8     status;
    u8     css;
    __le16 special;
};

#define RX_DD   BIT(0)
#define RX_EOP  BIT(1)
#define TX_EOP  BIT(0)
#define TX_IFCS BIT(1)
#define TX_RS   BIT(3)
#define TX_DD   BIT(0)

#define RING   256
#define RX_BUF 2048

struct e1000
{
    struct pci_dev    *pdev;
    struct net_device *netdev;
    struct napi_struct napi;
    u8 __iomem        *registers;
    bool               pcie;
    u32                interrupts;  ///< What IMS enables.

    struct rx_desc *rx;
    dma_addr_t      rx_dma;
    struct sk_buff *rx_skb[RING];
    unsigned        rx_next;  ///< The next descriptor the card fills.

    struct tx_desc *tx;
    dma_addr_t      tx_dma;
    struct sk_buff *tx_skb[RING];
    unsigned        tx_next;   ///< The next free descriptor.
    unsigned        tx_clean;  ///< The oldest one in use.
};

static u32 rd(struct e1000 *e, u32 reg) { return readl(e->registers + reg); }

static void wr(struct e1000 *e, u32 reg, u32 value) { writel(value, e->registers + reg); }

static u16 eeprom_read(struct e1000 *e, u8 word)
{
    u32 done  = e->pcie ? EERD_DONE_E : EERD_DONE;
    u32 shift = e->pcie ? EERD_ADDR_SHIFT_E : EERD_ADDR_SHIFT;

    wr(e, REG_EERD, EERD_START | (u32)word << shift);

    for(int i = 0; i < 10000; i++)
    {
        u32 v = rd(e, REG_EERD);

        if(v & done) return (u16)(v >> 16);

        udelay(5);
    }

    return 0xFFFF;
}

static void read_mac(struct e1000 *e, u8 *mac)
{
    u32 low = rd(e, REG_RAL0), high = rd(e, REG_RAH0);

    // The card loads its address from the EEPROM into RAL0 and RAH0 at reset; else it is read from the EEPROM.
    if(high & RAH_AV)
    {
        for(int i = 0; i < 4; i++) mac[i] = (u8)(low >> (8 * i));

        mac[4] = (u8)high;
        mac[5] = (u8)(high >> 8);
    }
    else
        for(int i = 0; i < 3; i++)
        {
            u16 w = eeprom_read(e, (u8)i);

            mac[2 * i]     = (u8)w;
            mac[2 * i + 1] = (u8)(w >> 8);
        }
}

static void write_mac(struct e1000 *e, const u8 *mac)
{
    wr(e, REG_RAL0, (u32)mac[0] | (u32)mac[1] << 8 | (u32)mac[2] << 16 | (u32)mac[3] << 24);
    wr(e, REG_RAH0, (u32)mac[4] | (u32)mac[5] << 8 | RAH_AV);
}

static bool refill_one(struct e1000 *e, unsigned i)
{
    struct sk_buff *skb = netdev_alloc_skb(e->netdev, RX_BUF);

    if(!skb) return false;

    e->rx_skb[i]     = skb;
    e->rx[i].address = cpu_to_le64(dma_map_single(&e->pdev->dev, skb->data, RX_BUF, DMA_FROM_DEVICE));
    e->rx[i].status  = 0;
    e->rx[i].length  = 0;
    return true;
}

static void reclaim_tx(struct e1000 *e)
{
    while(e->tx_clean != e->tx_next && (READ_ONCE(e->tx[e->tx_clean].status) & TX_DD))
    {
        struct sk_buff *skb = e->tx_skb[e->tx_clean];

        if(skb)
        {
            e->netdev->stats.tx_packets++;
            e->netdev->stats.tx_bytes += skb->len;
            dev_consume_skb_any(skb);
            e->tx_skb[e->tx_clean] = NULL;
        }

        e->tx_clean = (e->tx_clean + 1) % RING;
    }

    if(netif_queue_stopped(e->netdev) && (e->tx_next + 1) % RING != e->tx_clean) netif_wake_queue(e->netdev);
}

static void check_link(struct e1000 *e)
{
    bool up = rd(e, REG_STATUS) & STATUS_LU;

    if(up && !netif_carrier_ok(e->netdev))
        netif_carrier_on(e->netdev);
    else if(!up && netif_carrier_ok(e->netdev))
        netif_carrier_off(e->netdev);
}

static int e1000_poll(struct napi_struct *napi, int budget)
{
    struct e1000 *e    = container_of(napi, struct e1000, napi);
    int           done = 0;

    reclaim_tx(e);

    while(done < budget)
    {
        struct rx_desc *d = &e->rx[e->rx_next];

        if(!(READ_ONCE(d->status) & RX_DD)) break;

        dma_rmb();

        struct sk_buff *skb    = e->rx_skb[e->rx_next];
        unsigned        length = le16_to_cpu(d->length);

        // Frames that span descriptors, or with errors, are dropped: 2 KiB holds any frame of a 1500-byte MTU.
        if(!(d->status & RX_EOP) || d->errors || length < ETH_HLEN || length > RX_BUF)
        {
            e->netdev->stats.rx_errors++;
            d->status = 0;
        }
        else if(refill_one(e, e->rx_next))
        {
            skb_put(skb, length);
            skb->protocol = eth_type_trans(skb, e->netdev);
            e->netdev->stats.rx_packets++;
            e->netdev->stats.rx_bytes += length;
            napi_gro_receive(napi, skb);
            done++;
        }
        else
        {
            // No memory for a new buffer: this frame is lost, and its buffer used again.
            e->netdev->stats.rx_dropped++;
            d->status = 0;
        }

        wmb();
        wr(e, REG_RDT, e->rx_next);
        e->rx_next = (e->rx_next + 1) % RING;
    }

    if(done < budget)
    {
        napi_complete_done(napi, done);
        wr(e, REG_IMS, e->interrupts);
    }

    return done;
}

static irqreturn_t e1000_interrupt(int irq, void *context)
{
    struct e1000 *e = context;
    (void)irq;

    u32 cause = rd(e, REG_ICR);

    // A vector of its own is the card's: with MSI-X the cause may be cleared already.
    if(!cause && !e->pdev->msix_enabled && !e->pdev->msi_enabled) return IRQ_NONE;

    if(cause & ICR_LSC) check_link(e);

    // Quiet until the poll has done its work.
    wr(e, REG_IMC, ~0U);
    napi_schedule(&e->napi);
    return IRQ_HANDLED;
}

static netdev_tx_t e1000_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct e1000 *e = netdev_priv(netdev);

    reclaim_tx(e);

    unsigned next = (e->tx_next + 1) % RING;

    if(next == e->tx_clean)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    struct tx_desc *d = &e->tx[e->tx_next];

    e->tx_skb[e->tx_next] = skb;
    d->address            = cpu_to_le64(dma_map_single(&e->pdev->dev, skb->data, skb->len, DMA_TO_DEVICE));
    d->length             = cpu_to_le16((u16)skb->len);
    d->cso                = 0;
    d->command            = TX_EOP | TX_IFCS | TX_RS;
    d->status             = 0;
    d->css                = 0;
    d->special            = 0;
    e->tx_next            = next;
    wmb();
    wr(e, REG_TDT, e->tx_next);

    if((e->tx_next + 1) % RING == e->tx_clean) netif_stop_queue(netdev);

    return NETDEV_TX_OK;
}

static void e1000_set_rx_mode(struct net_device *netdev)
{
    struct e1000 *e    = netdev_priv(netdev);
    u32           rctl = rd(e, REG_RCTL) & ~(RCTL_UPE | RCTL_MPE);

    if(netdev->flags & IFF_PROMISC)
        rctl |= RCTL_UPE | RCTL_MPE;
    else if(netdev->flags & IFF_ALLMULTI)
        rctl |= RCTL_MPE;

    wr(e, REG_RCTL, rctl);
}

static int e1000_set_mac(struct net_device *netdev, void *pointer)
{
    struct e1000    *e       = netdev_priv(netdev);
    struct sockaddr *address = pointer;

    if(!is_valid_ether_addr((const u8 *)address->sa_data)) return -EINVAL;

    eth_hw_addr_set(netdev, (const u8 *)address->sa_data);
    write_mac(e, netdev->dev_addr);
    return 0;
}

static int e1000_open(struct net_device *netdev)
{
    struct e1000 *e = netdev_priv(netdev);

    e->rx_next = e->tx_next = e->tx_clean = 0;

    for(unsigned i = 0; i < RING; i++)
        if(!refill_one(e, i)) return -ENOMEM;

    write_mac(e, netdev->dev_addr);

    for(int i = 0; i < 128; i++) wr(e, REG_MTA + 4 * i, 0);

    wr(e, REG_RDBAL, lower_32_bits(e->rx_dma));
    wr(e, REG_RDBAH, upper_32_bits(e->rx_dma));
    wr(e, REG_RDLEN, RING * sizeof(struct rx_desc));
    wr(e, REG_RDH, 0);
    wr(e, REG_RDT, RING - 1);
    wr(e, REG_RDTR, 0);
    wr(e, REG_RCTL, RCTL_EN | RCTL_BAM | RCTL_SECRC);

    wr(e, REG_TDBAL, lower_32_bits(e->tx_dma));
    wr(e, REG_TDBAH, upper_32_bits(e->tx_dma));
    wr(e, REG_TDLEN, RING * sizeof(struct tx_desc));
    wr(e, REG_TDH, 0);
    wr(e, REG_TDT, 0);
    wr(e, REG_TIPG, TIPG_COPPER);
    wr(e, REG_TCTL, TCTL_EN | TCTL_PSP | TCTL_CT | TCTL_COLD);

    napi_enable(&e->napi);
    netif_start_queue(netdev);
    check_link(e);
    rd(e, REG_ICR);
    wr(e, REG_IMS, e->interrupts);
    return 0;
}

static int e1000_stop(struct net_device *netdev)
{
    struct e1000 *e = netdev_priv(netdev);

    wr(e, REG_IMC, ~0U);
    wr(e, REG_RCTL, 0);
    wr(e, REG_TCTL, 0);
    netif_stop_queue(netdev);
    napi_disable(&e->napi);

    for(unsigned i = 0; i < RING; i++)
    {
        kfree_skb(e->rx_skb[i]);
        kfree_skb(e->tx_skb[i]);
        e->rx_skb[i] = e->tx_skb[i] = NULL;
    }

    return 0;
}

static const struct net_device_ops e1000_ops = {
    .ndo_open            = e1000_open,
    .ndo_stop            = e1000_stop,
    .ndo_start_xmit      = e1000_xmit,
    .ndo_set_rx_mode     = e1000_set_rx_mode,
    .ndo_set_mac_address = e1000_set_mac,
};

static void reset(struct e1000 *e)
{
    wr(e, REG_IMC, ~0U);
    wr(e, REG_CTRL, rd(e, REG_CTRL) | CTRL_RST);
    mdelay(10);

    for(int i = 0; i < 1000 && (rd(e, REG_CTRL) & CTRL_RST); i++) udelay(100);

    wr(e, REG_IMC, ~0U);
    rd(e, REG_ICR);
    wr(e, REG_CTRL, (rd(e, REG_CTRL) | CTRL_SLU | CTRL_ASDE));
}

/// The cards' names, for the announcement (D135).
static const char *const card_names[] = {
    "Intel 82571EB", "Intel 82572EI",     "Intel 82573V",  "Intel 82573E",  "Intel 82573L",
    "Intel 82574L",  "Intel 82574LA",     "Intel 82583V",  "Intel 82542",   "Intel 82543GC",
    "Intel 82544EI", "Intel 82544GC",     "Intel 82540EM", "Intel 82545EM", "Intel 82546EB",
    "Intel 82541EI", "Intel 82540EM LOM", "Intel 82540EP", "Intel 82547EI", "Intel 82545GM",
    "Intel 82547GI", "Intel 82541GI",     "Intel 82541ER", "Intel 82546GB", "Intel 82541PI",
};

static int e1000_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    struct net_device *netdev = alloc_etherdev(sizeof(struct e1000));

    if(!netdev) return -ENOMEM;

    struct e1000 *e = netdev_priv(netdev);
    int           r = -ENODEV;
    u8            mac[ETH_ALEN];

    e->pdev   = pdev;
    e->netdev = netdev;
#ifdef E1000E
    e->pcie = true;
#endif
    SET_NETDEV_DEV(netdev, &pdev->dev);
    pci_set_drvdata(pdev, e);

    if(pci_enable_device(pdev) || !(pci_resource_flags(pdev, 0) & IORESOURCE_MEM)) goto fail;

    pci_set_master(pdev);
    e->registers = pci_iomap(pdev, 0, 0x20000);

    if(!e->registers) goto fail;

    e->rx = dma_alloc_coherent(&pdev->dev, RING * sizeof(struct rx_desc), &e->rx_dma, GFP_KERNEL);
    e->tx = dma_alloc_coherent(&pdev->dev, RING * sizeof(struct tx_desc), &e->tx_dma, GFP_KERNEL);

    if(!e->rx || !e->tx)
    {
        r = -ENOMEM;
        goto fail;
    }

    reset(e);
    read_mac(e, mac);

    if(is_valid_ether_addr(mac))
        eth_hw_addr_set(netdev, mac);
    else
    {
        dev_warn(&pdev->dev, "no valid address in the EEPROM: a random one");
        eth_hw_addr_random(netdev);
    }

    if((r = request_irq(pdev->irq, e1000_interrupt, IRQF_SHARED, DRV_NAME, e)) < 0) goto fail;

    // With MSI-X, the 82574 sends its receive, transmit and other causes to vector 0.
    e->interrupts = INTERRUPTS;

    if(e->pcie && pdev->msix_enabled)
    {
        wr(e, REG_IVAR, BIT(3) | BIT(11) | BIT(19));
        e->interrupts = INTERRUPTS_MSIX;
    }

    netdev->netdev_ops = &e1000_ops;
    netif_napi_add(netdev, &e->napi, e1000_poll);
    netif_carrier_off(netdev);

    netdev->dos64_card = card_names[id->driver_data];

    if((r = register_netdev(netdev)) < 0)
    {
        free_irq(pdev->irq, e);
        goto fail;
    }

    dev_info(&pdev->dev, "Intel %04x card %s", pdev->device, netdev->name);
    return 0;

fail:
    if(e->rx) dma_free_coherent(&pdev->dev, RING * sizeof(struct rx_desc), e->rx, e->rx_dma);
    if(e->tx) dma_free_coherent(&pdev->dev, RING * sizeof(struct tx_desc), e->tx, e->tx_dma);
    free_netdev(netdev);
    return r;
}

static void e1000_remove(struct pci_dev *pdev)
{
    struct e1000 *e = pci_get_drvdata(pdev);

    unregister_netdev(e->netdev);
    free_irq(pdev->irq, e);
    reset(e);
    dma_free_coherent(&pdev->dev, RING * sizeof(struct rx_desc), e->rx, e->rx_dma);
    dma_free_coherent(&pdev->dev, RING * sizeof(struct tx_desc), e->tx, e->tx_dma);
    free_netdev(e->netdev);
}

static const struct pci_device_id e1000_ids[] = {
#ifdef E1000E
    {PCI_VDEVICE(INTEL, 0x105E), .driver_data = 0}, // 82571EB
    {PCI_VDEVICE(INTEL, 0x105F), .driver_data = 0},
    {PCI_VDEVICE(INTEL, 0x1060), .driver_data = 0},
    {PCI_VDEVICE(INTEL, 0x107D), .driver_data = 1}, // 82572EI
    {PCI_VDEVICE(INTEL, 0x107E), .driver_data = 1},
    {PCI_VDEVICE(INTEL, 0x107F), .driver_data = 1},
    {PCI_VDEVICE(INTEL, 0x108B), .driver_data = 2}, // 82573V
    {PCI_VDEVICE(INTEL, 0x108C), .driver_data = 3}, // 82573E
    {PCI_VDEVICE(INTEL, 0x109A), .driver_data = 4}, // 82573L
    {PCI_VDEVICE(INTEL, 0x10B9), .driver_data = 1}, // 82572EI
    {PCI_VDEVICE(INTEL, 0x10D3), .driver_data = 5}, // 82574L
    {PCI_VDEVICE(INTEL, 0x10F6), .driver_data = 6}, // 82574LA
    {PCI_VDEVICE(INTEL, 0x150C), .driver_data = 7}, // 82583V
#else
    {PCI_VDEVICE(INTEL, 0x1000), .driver_data = 8},  // 82542
    {PCI_VDEVICE(INTEL, 0x1001), .driver_data = 9},  // 82543GC
    {PCI_VDEVICE(INTEL, 0x1004), .driver_data = 9},
    {PCI_VDEVICE(INTEL, 0x1008), .driver_data = 10},  // 82544EI
    {PCI_VDEVICE(INTEL, 0x1009), .driver_data = 10},
    {PCI_VDEVICE(INTEL, 0x100C), .driver_data = 11},  // 82544GC
    {PCI_VDEVICE(INTEL, 0x100D), .driver_data = 11},
    {PCI_VDEVICE(INTEL, 0x100E), .driver_data = 12},  // 82540EM, QEMU's e1000
    {PCI_VDEVICE(INTEL, 0x100F), .driver_data = 13},  // 82545EM
    {PCI_VDEVICE(INTEL, 0x1010), .driver_data = 14},  // 82546EB
    {PCI_VDEVICE(INTEL, 0x1011), .driver_data = 14},
    {PCI_VDEVICE(INTEL, 0x1012), .driver_data = 14},
    {PCI_VDEVICE(INTEL, 0x1013), .driver_data = 15},  // 82541EI
    {PCI_VDEVICE(INTEL, 0x1015), .driver_data = 16},  // 82540EM LOM
    {PCI_VDEVICE(INTEL, 0x1016), .driver_data = 17},  // 82540EP
    {PCI_VDEVICE(INTEL, 0x1017), .driver_data = 17},
    {PCI_VDEVICE(INTEL, 0x1018), .driver_data = 15},  // 82541EI
    {PCI_VDEVICE(INTEL, 0x1019), .driver_data = 18},  // 82547EI
    {PCI_VDEVICE(INTEL, 0x101A), .driver_data = 18},
    {PCI_VDEVICE(INTEL, 0x101D), .driver_data = 14},  // 82546EB
    {PCI_VDEVICE(INTEL, 0x101E), .driver_data = 17},  // 82540EP
    {PCI_VDEVICE(INTEL, 0x1026), .driver_data = 19},  // 82545GM
    {PCI_VDEVICE(INTEL, 0x1027), .driver_data = 19},
    {PCI_VDEVICE(INTEL, 0x1028), .driver_data = 19},
    {PCI_VDEVICE(INTEL, 0x1075), .driver_data = 20},  // 82547GI
    {PCI_VDEVICE(INTEL, 0x1076), .driver_data = 21},  // 82541GI
    {PCI_VDEVICE(INTEL, 0x1077), .driver_data = 21},
    {PCI_VDEVICE(INTEL, 0x1078), .driver_data = 22},  // 82541ER
    {PCI_VDEVICE(INTEL, 0x1079), .driver_data = 23},  // 82546GB
    {PCI_VDEVICE(INTEL, 0x107A), .driver_data = 23},
    {PCI_VDEVICE(INTEL, 0x107B), .driver_data = 23},
    {PCI_VDEVICE(INTEL, 0x107C), .driver_data = 24},  // 82541PI
    {PCI_VDEVICE(INTEL, 0x108A), .driver_data = 23},  // 82546GB
    {PCI_VDEVICE(INTEL, 0x1099), .driver_data = 23},
    {PCI_VDEVICE(INTEL, 0x10B5), .driver_data = 23},
#endif
    {0},
};

MODULE_DEVICE_TABLE(pci, e1000_ids);

static struct pci_driver e1000_driver = {
    .name     = DRV_NAME,
    .id_table = e1000_ids,
    .probe    = e1000_probe,
    .remove   = e1000_remove,
};

module_pci_driver(e1000_driver);