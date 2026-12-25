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
 * @file tulip.c
 * @brief TULIP.SYS: DEC's 21x4x Tulip Ethernet controllers, the 21040, 21041, 21140 and 21142/21143.
 *
 * Written from DEC's 21041, 21140A and 21143 hardware reference manuals, on DOS64's Linux driver interface (D128):
 * Linux's tulip and de2104x are GPL-2.0-only, so they are not ported. Rings of 32 receive and 16 transmit descriptors
 * in ring mode, with 1536-byte buffers frames are copied in and out of. The receive filter is loaded by a setup frame
 * of 16 perfect addresses, sent as the first frame, with every multicast group passed. The address is in the serial
 * ROM (21041 and later, words 10 to 12, a 93C46 or a 93C66) read through CSR9, or in the 21040's address ROM, read a
 * byte at a time. Media selection is left as the card's firmware set it, so the link is taken as up. The chips have no
 * MSI: the interrupt comes on the card's INTx line where ACPI routes it, else the kernel polls the card
 * (dos64k_pci_interrupt). The handler acknowledges every cause in CSR5 and clears CSR7, which takes the line down, and
 * the poll enables the causes again when it is done; CSR9's serial ROM is read only before the handler is installed.
 */

#define DRV_NAME        "tulip"
#define DOS64_LINK_NAME "TULIP"

#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/pci.h>

/// The CSRs, 8 bytes apart.
#define CSR(n) ((n) * 8)

#define CSR0_SWR    0x00000001
#define CSR0_PBL_16 0x00001000

#define CSR5_TI  0x00000001
#define CSR5_TU  0x00000004
#define CSR5_UNF 0x00000020
#define CSR5_RI  0x00000040
#define CSR5_RU  0x00000080
#define CSR5_FBE 0x00002000
#define CSR5_AIS 0x00008000
#define CSR5_NIS 0x00010000
#define CSR5_ACK 0x0001FFFF
#define CSR5_RS  0x000E0000
#define CSR5_TS  0x00700000

#define CSR6_SR 0x00000002
#define CSR6_PR 0x00000040
#define CSR6_PM 0x00000080
#define CSR6_FD 0x00000200
#define CSR6_ST 0x00002000
#define CSR6_SF 0x00200000

#define INTERRUPTS (CSR5_TI | CSR5_RI | CSR5_RU | CSR5_UNF | CSR5_FBE | CSR5_AIS | CSR5_NIS)

#define CSR9_SR_CS 0x00000001
#define CSR9_SR_SK 0x00000002
#define CSR9_SR_DI 0x00000004
#define CSR9_SR_DO 0x00000008
#define CSR9_SR    0x00000800
#define CSR9_RD    0x00004000

/// Descriptors.
#define DES0_OWN  0x80000000
#define RDES0_ES  0x00008000
#define RDES0_FS  0x00000200
#define RDES0_LS  0x00000100
#define TDES0_ES  0x00008000
#define DES1_ER   0x02000000  ///< The ring's end: receive RER, transmit TER.
#define TDES1_IC  0x80000000
#define TDES1_LS  0x40000000
#define TDES1_FS  0x20000000
#define TDES1_SET 0x08000000

#define RX_SLOTS   32
#define TX_SLOTS   16
#define BUFFER     1536
#define SETUP_SIZE 192

struct desc
{
    __le32 status;
    __le32 control;
    __le32 buffer1;
    __le32 buffer2;
};

struct shared
{
    struct desc rx[RX_SLOTS];
    struct desc tx[TX_SLOTS];
    u8          setup[SETUP_SIZE];
    u8          rx_buffers[RX_SLOTS][BUFFER];
    u8          tx_buffers[TX_SLOTS][BUFFER];
};

struct tulip
{
    struct pci_dev    *pdev;
    struct net_device *netdev;
    struct napi_struct napi;
    void __iomem      *io;
    struct shared     *shared;
    dma_addr_t         shared_dma;
    unsigned           rx_next, tx_next, tx_clean, tx_busy;
    u32                csr6;
};

static u32 r32(struct tulip *t, unsigned reg) { return ioread32((u8 __iomem *)t->io + reg); }

static void w32(struct tulip *t, unsigned reg, u32 v) { iowrite32(v, (u8 __iomem *)t->io + reg); }

static u32 dma_of(struct tulip *t, const void *pointer)
{ return (u32)(t->shared_dma + (dma_addr_t)((const u8 *)pointer - (const u8 *)t->shared)); }

/// The serial ROM, a 93C46 or larger, on CSR9.

static void srom_write(struct tulip *t, u32 value)
{
    w32(t, CSR(9), CSR9_SR | CSR9_RD | value);
    r32(t, CSR(9));
    udelay(2);
}

/** Reads @p word of a serial ROM with @p width address bits: 6 for a 93C46, 8 for a 93C66. */
static u16 srom_read(struct tulip *t, unsigned word, unsigned width)
{
    u16 value = 0;

    srom_write(t, 0);
    srom_write(t, CSR9_SR_CS);

    // Start bit, the read opcode (10), then the address, most significant bit first.
    u32 command = 0x6u << width | word;

    for(int i = (int)width + 2; i >= 0; i--)
    {
        u32 bit = (command >> i) & 1 ? CSR9_SR_DI : 0;

        srom_write(t, CSR9_SR_CS | bit);
        srom_write(t, CSR9_SR_CS | bit | CSR9_SR_SK);
        srom_write(t, CSR9_SR_CS | bit);
    }

    for(int i = 0; i < 16; i++)
    {
        srom_write(t, CSR9_SR_CS | CSR9_SR_SK);
        value = (u16)(value << 1 | ((r32(t, CSR(9)) & CSR9_SR_DO) ? 1 : 0));
        srom_write(t, CSR9_SR_CS);
    }

    srom_write(t, 0);
    w32(t, CSR(9), 0);
    return value;
}

/** Reads the card's address: the 21040's address ROM a byte at a time, the others' serial ROM. */
static void read_address(struct tulip *t, u8 *mac)
{
    if(t->pdev->device == 0x0002)
    {
        w32(t, CSR(9), 0);

        for(int i = 0; i < ETH_ALEN; i++)
        {
            u32 value = 0x80000000;

            for(int tries = 0; tries < 10000 && (value & 0x80000000); tries++) value = r32(t, CSR(9));

            mac[i] = (u8)value;
        }

        return;
    }

    // A 93C46, as most cards have, else a 93C66.
    for(unsigned width = 6; width <= 8; width += 2)
    {
        for(unsigned i = 0; i < 3; i++)
        {
            u16 word = srom_read(t, 10 + i, width);

            mac[2 * i]     = (u8)word;
            mac[2 * i + 1] = (u8)(word >> 8);
        }

        if(is_valid_ether_addr(mac)) return;
    }
}

/// The chip.

static void reset(struct tulip *t)
{
    w32(t, CSR(0), CSR0_SWR);
    udelay(100);
    w32(t, CSR(0), CSR0_PBL_16);
    w32(t, CSR(7), 0);
}

/** Fills the setup frame: our address, the broadcast address, then ours again in the rest of the 16 entries. */
static void fill_setup(struct tulip *t)
{
    u8       *s   = t->shared->setup;
    const u8 *mac = t->netdev->dev_addr;

    memset(s, 0, SETUP_SIZE);

    for(unsigned entry = 0; entry < 16; entry++)
    {
        static const u8 broadcast[ETH_ALEN] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
        const u8       *a                   = entry == 1 ? broadcast : mac;

        // Each address is three longwords, two bytes in the low half of each.
        for(unsigned i = 0; i < 3; i++)
        {
            s[entry * 12 + i * 4]     = a[2 * i];
            s[entry * 12 + i * 4 + 1] = a[2 * i + 1];
        }
    }
}

static void tx_post(struct tulip *t, u32 buffer, u32 control)
{
    unsigned     slot = t->tx_next;
    struct desc *d    = &t->shared->tx[slot];

    d->buffer1 = cpu_to_le32(buffer);
    d->buffer2 = 0;
    d->control = cpu_to_le32(control | TDES1_IC | (slot == TX_SLOTS - 1 ? DES1_ER : 0));
    dma_wmb();
    WRITE_ONCE(d->status, cpu_to_le32(DES0_OWN));
    wmb();

    t->tx_next = (slot + 1) % TX_SLOTS;
    t->tx_busy++;
    w32(t, CSR(1), 0);  // Transmit poll demand.
}

static void start_chip(struct tulip *t)
{
    struct shared *s = t->shared;

    reset(t);

    for(unsigned i = 0; i < RX_SLOTS; i++)
    {
        s->rx[i].buffer1 = cpu_to_le32(dma_of(t, s->rx_buffers[i]));
        s->rx[i].buffer2 = 0;
        s->rx[i].control = cpu_to_le32(BUFFER | (i == RX_SLOTS - 1 ? DES1_ER : 0));
        s->rx[i].status  = cpu_to_le32(DES0_OWN);
    }

    for(unsigned i = 0; i < TX_SLOTS; i++)
    {
        s->tx[i].status  = 0;
        s->tx[i].control = cpu_to_le32(i == TX_SLOTS - 1 ? DES1_ER : 0);
    }

    t->rx_next = t->tx_next = t->tx_clean = t->tx_busy = 0;
    wmb();

    w32(t, CSR(3), dma_of(t, s->rx));
    w32(t, CSR(4), dma_of(t, s->tx));
    w32(t, CSR(5), CSR5_ACK);
    w32(t, CSR(7), INTERRUPTS);

    t->csr6 = CSR6_SF | CSR6_FD | CSR6_PM | CSR6_ST | CSR6_SR | (t->netdev->flags & IFF_PROMISC ? CSR6_PR : 0);
    w32(t, CSR(6), t->csr6);

    // The address filter, before any other frame.
    fill_setup(t);
    tx_post(t, dma_of(t, s->setup), TDES1_SET | SETUP_SIZE);
    w32(t, CSR(2), 0);  // Receive poll demand.
}

static void reclaim_tx(struct tulip *t)
{
    while(t->tx_busy)
    {
        struct desc *d       = &t->shared->tx[t->tx_clean];
        u32          status  = le32_to_cpu(READ_ONCE(d->status));
        u32          control = le32_to_cpu(d->control);

        if(status & DES0_OWN) break;

        if(!(control & TDES1_SET))
        {
            if(status & TDES0_ES)
                t->netdev->stats.tx_errors++;
            else
            {
                t->netdev->stats.tx_packets++;
                t->netdev->stats.tx_bytes += control & 0x7FF;
            }
        }

        t->tx_clean = (t->tx_clean + 1) % TX_SLOTS;
        t->tx_busy--;
    }

    if(netif_queue_stopped(t->netdev) && t->tx_busy < TX_SLOTS) netif_wake_queue(t->netdev);
}

static int tulip_poll(struct napi_struct *napi, int budget)
{
    struct tulip *t    = container_of(napi, struct tulip, napi);
    int           done = 0;

    reclaim_tx(t);

    while(done < budget)
    {
        struct desc *d      = &t->shared->rx[t->rx_next];
        u32          status = le32_to_cpu(READ_ONCE(d->status));

        if(status & DES0_OWN) break;

        dma_rmb();

        unsigned length = (status >> 16) & 0x3FFF;  // With the checksum.

        if((status & (RDES0_ES | RDES0_FS | RDES0_LS)) != (RDES0_FS | RDES0_LS) || length < ETH_ZLEN + ETH_FCS_LEN ||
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

        dma_wmb();
        WRITE_ONCE(d->status, cpu_to_le32(DES0_OWN));
        t->rx_next = (t->rx_next + 1) % RX_SLOTS;
        done++;
    }

    // A receiver that ran out of descriptors waits for a poll demand.
    w32(t, CSR(2), 0);

    if(done < budget)
    {
        napi_complete_done(napi, done);
        w32(t, CSR(7), INTERRUPTS);
    }

    return done;
}

static irqreturn_t tulip_interrupt(int irq, void *context)
{
    struct tulip *t = context;
    (void)irq;

    u32 status = r32(t, CSR(5));

    if(!(status & (CSR5_NIS | CSR5_AIS)) || status == 0xFFFFFFFF) return IRQ_NONE;

    w32(t, CSR(5), status & CSR5_ACK);

    if(status & CSR5_RU) t->netdev->stats.rx_over_errors++;

    if(status & CSR5_FBE) netdev_err(t->netdev, "bus error (CSR5 %08x)", status);

    w32(t, CSR(7), 0);
    napi_schedule(&t->napi);
    return IRQ_HANDLED;
}

static netdev_tx_t tulip_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct tulip *t = netdev_priv(netdev);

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

    unsigned slot   = t->tx_next;
    unsigned length = skb->len < ETH_ZLEN ? ETH_ZLEN : skb->len;
    u8      *buffer = t->shared->tx_buffers[slot];

    memcpy(buffer, skb->data, skb->len);

    if(length > skb->len) memset(buffer + skb->len, 0, length - skb->len);

    dev_consume_skb_any(skb);
    tx_post(t, dma_of(t, buffer), TDES1_FS | TDES1_LS | length);

    if(t->tx_busy == TX_SLOTS) netif_stop_queue(netdev);

    return NETDEV_TX_OK;
}

/** The receive mode is in CSR6, which is written with the receiver and transmitter stopped, as the manuals ask. */
static void tulip_set_rx_mode(struct net_device *netdev)
{
    struct tulip *t = netdev_priv(netdev);

    if(!netif_running(netdev)) return;

    u32 csr6 = (t->csr6 & ~CSR6_PR) | (netdev->flags & IFF_PROMISC ? CSR6_PR : 0);

    w32(t, CSR(6), csr6 & ~(CSR6_SR | CSR6_ST));

    for(int i = 0; i < 1000 && (r32(t, CSR(5)) & (CSR5_RS | CSR5_TS)); i++) udelay(10);

    t->csr6 = csr6;
    w32(t, CSR(6), csr6);
    w32(t, CSR(2), 0);
}

static int tulip_open(struct net_device *netdev)
{
    struct tulip *t = netdev_priv(netdev);

    start_chip(t);
    napi_enable(&t->napi);
    netif_start_queue(netdev);
    netif_carrier_on(netdev);
    return 0;
}

static int tulip_stop(struct net_device *netdev)
{
    struct tulip *t = netdev_priv(netdev);

    w32(t, CSR(7), 0);
    w32(t, CSR(6), 0);
    netif_stop_queue(netdev);
    napi_disable(&t->napi);
    netif_carrier_off(netdev);
    return 0;
}

static const struct net_device_ops tulip_ops = {
    .ndo_open        = tulip_open,
    .ndo_stop        = tulip_stop,
    .ndo_start_xmit  = tulip_xmit,
    .ndo_set_rx_mode = tulip_set_rx_mode,
};

static const char *chip_name(struct pci_dev *pdev)
{
    switch(pdev->device)
    {
        case 0x0002:
            return "DEC 21040 Tulip";
        case 0x0014:
            return "DEC 21041 Tulip Plus";
        case 0x0009:
            return "DEC 21140 Tulip";
        default:
            return pdev->revision >= 0x30 ? "DEC 21143 Tulip" : "DEC 21142 Tulip";
    }
}

static int tulip_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    (void)id;

    if(pci_enable_device(pdev)) return -ENODEV;

    pci_set_master(pdev);

    struct net_device *netdev = alloc_etherdev(sizeof(struct tulip));

    if(!netdev) return -ENOMEM;

    struct tulip *t = netdev_priv(netdev);
    int           r = -ENODEV;
    u8            mac[ETH_ALEN];

    t->pdev   = pdev;
    t->netdev = netdev;
    SET_NETDEV_DEV(netdev, &pdev->dev);
    pci_set_drvdata(pdev, t);

    // The CSRs as ports in BAR 0, or in memory in BAR 1.
    t->io = pci_resource_flags(pdev, 0) & IORESOURCE_IO ? pci_iomap(pdev, 0, 0x80) : pci_iomap(pdev, 1, 0x80);

    if(!t->io) goto fail;

    reset(t);
    read_address(t, mac);

    if(is_valid_ether_addr(mac))
        eth_hw_addr_set(netdev, mac);
    else
        eth_hw_addr_random(netdev);

    r         = -ENOMEM;
    t->shared = dma_alloc_coherent(&pdev->dev, sizeof(struct shared), &t->shared_dma, GFP_KERNEL);

    if(!t->shared) goto fail;

    if((r = request_irq(pdev->irq, tulip_interrupt, IRQF_SHARED, DRV_NAME, t)) < 0) goto fail;

    netdev->netdev_ops = &tulip_ops;
    netdev->dos64_card = chip_name(pdev);
    netif_napi_add(netdev, &t->napi, tulip_poll);
    netif_carrier_off(netdev);

    if((r = register_netdev(netdev)) < 0)
    {
        free_irq(pdev->irq, t);
        goto fail;
    }

    return 0;

fail:
    if(t->shared) dma_free_coherent(&pdev->dev, sizeof(struct shared), t->shared, t->shared_dma);

    free_netdev(netdev);
    return r;
}

static void tulip_remove(struct pci_dev *pdev)
{
    struct tulip *t = pci_get_drvdata(pdev);

    unregister_netdev(t->netdev);
    free_irq(pdev->irq, t);
    reset(t);
    dma_free_coherent(&pdev->dev, sizeof(struct shared), t->shared, t->shared_dma);
    free_netdev(t->netdev);
}

static const struct pci_device_id tulip_ids[] = {
    {PCI_DEVICE(0x1011, 0x0002)},  // DEC 21040
    {PCI_DEVICE(0x1011, 0x0014)},  // DEC 21041, LEMU's tulip-21041
    {PCI_DEVICE(0x1011, 0x0009)},  // DEC 21140
    {PCI_DEVICE(0x1011, 0x0019)},  // DEC 21142 and 21143, QEMU's tulip
    {0},
};

MODULE_DEVICE_TABLE(pci, tulip_ids);

static struct pci_driver tulip_driver = {
    .name     = DRV_NAME,
    .id_table = tulip_ids,
    .probe    = tulip_probe,
    .remove   = tulip_remove,
};

module_pci_driver(tulip_driver);