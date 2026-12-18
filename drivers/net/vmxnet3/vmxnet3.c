// SPDX-License-Identifier: ISC
/*
 * This file is part of DOS64.
 * Copyright (c) 2013 Tsubai Masanari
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
 * @file vmxnet3.c
 * @brief VMXNET3.SYS: VMware's paravirtual vmxnet3 network card, as VMware and QEMU (vmxnet3) offer it.
 *
 * Ported from OpenBSD's vmx(4) (if_vmx.c and if_vmxreg.h, ISC license, by Tsubai Masanari) to DOS64's Linux driver
 * interface (D128): its shared structures, descriptors, commands and generation bits are vmx's, its interface to the
 * system DOS64's. VMware publishes no datasheet, and Linux's vmxnet3 is GPL-2.0-only, so it is not ported.
 *
 * One queue: a transmit ring of 64 descriptors and its completion ring, and two receive rings of 128 and 32
 * descriptors and their completion ring, all with 2 KiB buffers frames are copied in and out of; no offloads. One
 * interrupt vector, which the device masks itself when it fires and the poll unmasks.
 */

#define DRV_NAME        "vmxnet3"
#define DOS64_LINK_NAME "VMXNET3"

#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/pci.h>

/// BAR 0 and BAR 1's registers.
#define BAR0_IMASK(irq) (0x000 + (irq) * 8)
#define BAR0_TXH        0x600
#define BAR0_RXH1       0x800
#define BAR0_RXH2       0xA00
#define BAR1_VRRS       0x000
#define BAR1_UVRS       0x008
#define BAR1_DSL        0x010
#define BAR1_DSH        0x018
#define BAR1_CMD        0x020
#define BAR1_INTR       0x038
#define BAR1_EVENT      0x040

#define CMD_ENABLE     0xCAFE0000
#define CMD_DISABLE    0xCAFE0001
#define CMD_RESET      0xCAFE0002
#define CMD_SET_RXMODE 0xCAFE0003
#define CMD_SET_FILTER 0xCAFE0004
#define CMD_GET_STATUS 0xF00D0000
#define CMD_GET_LINK   0xF00D0002
#define CMD_GET_MACL   0xF00D0003
#define CMD_GET_MACH   0xF00D0004

#define REV1_MAGIC        0xBABEFEE1
#define DRIVER_VERSION    0x00010000
#define GOS_64BIT         0x02
#define ICTRL_DISABLE_ALL 0x01
#define IMOD_ADAPTIVE     8

#define RXMODE_UCAST    0x01
#define RXMODE_MCAST    0x02
#define RXMODE_BCAST    0x04
#define RXMODE_ALLMULTI 0x08
#define RXMODE_PROMISC  0x10

#define EVENT_RQERROR 0x01
#define EVENT_TQERROR 0x02
#define EVENT_LINK    0x04

/// Descriptors.
#define TX_LEN_MASK   0x00003FFF
#define TX_GEN        0x00004000  ///< In word 2.
#define TX_EOP        0x00001000  ///< In word 3.
#define TX_COMPREQ    0x00002000
#define TXC_GEN       0x80000000  ///< In word 3.
#define TXC_EOPIDX    0x00000FFF
#define RX_LEN_MASK   0x00003FFF
#define RX_BTYPE_BODY 0x00004000
#define RX_GEN        0x80000000  ///< In word 2.
#define RXC_IDX       0x00000FFF  ///< In word 0.
#define RXC_EOP       0x00004000
#define RXC_SOP       0x00008000
#define RXC_QID_SHIFT 16
#define RXC_QID       0x3FF
#define RXC_LEN       0x00003FFF  ///< In word 2.
#define RXC_ERROR     0x00004000
#define RXC_GEN       0x80000000  ///< In word 3.

#define TX_SLOTS  64
#define RX1_SLOTS 128
#define RX2_SLOTS 32
#define BUFFER    2048

struct txdesc
{
    __le64 address;
    __le32 word2;
    __le32 word3;
};

struct txcompdesc
{ __le32 word0, word1, word2, word3; };

struct rxdesc
{
    __le64 address;
    __le32 word2;
    __le32 word3;
};

struct rxcompdesc
{ __le32 word0, word1, word2, word3; };

struct driver_shared
{
    u32 magic;
    u32 pad1;
    u32 version;
    u32 guest;
    u32 vmxnet3_revision;
    u32 upt_version;
    u64 upt_features;
    u64 driver_data;
    u64 queue_shared;
    u32 driver_data_len;
    u32 queue_shared_len;
    u32 mtu;
    u16 nrxsg_max;
    u8  ntxqueue;
    u8  nrxqueue;
    u32 reserved1[4];
    u8  automask;
    u8  nintr;
    u8  evintr;
    u8  modlevel[25];
    u32 ictrl;
    u32 reserved2[2];
    u32 rxmode;
    u16 mcast_tablelen;
    u16 pad2;
    u64 mcast_table;
    u32 vlan_filter[4096 / 32];

    struct
    {
        u32 version;
        u32 len;
        u64 paddr;
    } rss, pm, plugin;

    u32 event;
    u32 reserved3[5];
} __attribute__((packed));

struct txq_shared
{
    u32 npending;
    u32 intr_threshold;
    u64 reserved1;
    u64 cmd_ring;
    u64 data_ring;
    u64 comp_ring;
    u64 driver_data;
    u64 reserved2;
    u32 cmd_ring_len;
    u32 data_ring_len;
    u32 comp_ring_len;
    u32 driver_data_len;
    u8  intr_idx;
    u8  pad1[7];
    u8  stopped;
    u8  pad2[3];
    u32 error;
    u64 stats[10];
    u8  pad3[88];
} __attribute__((packed));

struct rxq_shared
{
    u8  update_rxhead;
    u8  pad1[7];
    u64 reserved1;
    u64 cmd_ring[2];
    u64 comp_ring;
    u64 driver_data;
    u64 reserved2;
    u32 cmd_ring_len[2];
    u32 comp_ring_len;
    u32 driver_data_len;
    u8  intr_idx;
    u8  pad2[7];
    u8  stopped;
    u8  pad3[3];
    u32 error;
    u64 stats[10];
    u8  pad4[88];
} __attribute__((packed));

/** Everything the device reads and writes, in one piece, the rings 512-byte aligned as vmx aligns them. */
struct shared
{
    struct txdesc        tx[TX_SLOTS];
    struct txcompdesc    txc[TX_SLOTS];
    struct rxdesc        rx1[RX1_SLOTS];
    struct rxdesc        rx2[RX2_SLOTS];
    struct rxcompdesc    rxc[RX1_SLOTS + RX2_SLOTS];
    struct txq_shared    txq __attribute__((aligned(128)));
    struct rxq_shared    rxq;
    struct driver_shared ds __attribute__((aligned(8)));
    u8                   tx_buffers[TX_SLOTS][BUFFER] __attribute__((aligned(512)));
    u8                   rx1_buffers[RX1_SLOTS][BUFFER];
    u8                   rx2_buffers[RX2_SLOTS][BUFFER];
};

struct vmxnet3
{
    struct pci_dev    *pdev;
    struct net_device *netdev;
    struct napi_struct napi;
    void __iomem      *bar0, *bar1;
    struct shared     *shared;
    dma_addr_t         shared_dma;
    unsigned           tx_prod, tx_cons, tx_busy;
    u32                tx_gen;
    unsigned           txc_next;
    u32                txc_gen;
    unsigned           rxc_next;
    u32                rxc_gen;
    unsigned           rx_fill[2];
    u32                rx_gen[2];
    bool               in_frame;  ///< A frame spans descriptors: dropped up to its end.
};

static u32 r1(struct vmxnet3 *v, unsigned reg) { return ioread32((u8 __iomem *)v->bar1 + reg); }

static void w0(struct vmxnet3 *v, unsigned reg, u32 value) { iowrite32(value, (u8 __iomem *)v->bar0 + reg); }

static void w1(struct vmxnet3 *v, unsigned reg, u32 value) { iowrite32(value, (u8 __iomem *)v->bar1 + reg); }

static u32 command(struct vmxnet3 *v, u32 cmd)
{
    w1(v, BAR1_CMD, cmd);
    return r1(v, BAR1_CMD);
}

static u64 dma_of(struct vmxnet3 *v, const void *pointer)
{ return v->shared_dma + (dma_addr_t)((const u8 *)pointer - (const u8 *)v->shared); }

static u8 *rx_buffer(struct vmxnet3 *v, unsigned ring, unsigned slot)
{ return ring ? v->shared->rx2_buffers[slot] : v->shared->rx1_buffers[slot]; }

/** Gives receive slot @p slot of ring @p ring back to the device, with the ring's current generation. */
static void rx_give(struct vmxnet3 *v, unsigned ring, unsigned slot)
{
    struct rxdesc *d = ring ? &v->shared->rx2[slot] : &v->shared->rx1[slot];

    d->address = cpu_to_le64(dma_of(v, rx_buffer(v, ring, slot)));
    d->word3   = 0;
    dma_wmb();
    WRITE_ONCE(d->word2, cpu_to_le32(BUFFER | (ring ? RX_BTYPE_BODY : 0) | v->rx_gen[ring]));
}

/** Fills the shared structures: vmx's vmxnet3_dma_init() and ring set-up, for one queue. */
static void init_shared(struct vmxnet3 *v)
{
    struct shared        *s  = v->shared;
    struct driver_shared *ds = &s->ds;

    memset(s, 0, offsetof(struct shared, tx_buffers));

    s->txq.intr_threshold  = 1;
    s->txq.cmd_ring        = dma_of(v, s->tx);
    s->txq.cmd_ring_len    = TX_SLOTS;
    s->txq.comp_ring       = dma_of(v, s->txc);
    s->txq.comp_ring_len   = TX_SLOTS;
    s->txq.driver_data     = ~0ULL;
    s->txq.stopped         = 1;
    s->rxq.cmd_ring[0]     = dma_of(v, s->rx1);
    s->rxq.cmd_ring[1]     = dma_of(v, s->rx2);
    s->rxq.cmd_ring_len[0] = RX1_SLOTS;
    s->rxq.cmd_ring_len[1] = RX2_SLOTS;
    s->rxq.comp_ring       = dma_of(v, s->rxc);
    s->rxq.comp_ring_len   = RX1_SLOTS + RX2_SLOTS;
    s->rxq.driver_data     = ~0ULL;
    s->rxq.stopped         = 1;

    ds->magic            = REV1_MAGIC;
    ds->version          = DRIVER_VERSION;
    ds->guest            = GOS_64BIT;
    ds->vmxnet3_revision = 1;
    ds->upt_version      = 1;
    ds->driver_data      = ~0ULL;
    ds->queue_shared     = dma_of(v, &s->txq);
    ds->queue_shared_len = sizeof(s->txq) + sizeof(s->rxq);
    ds->mtu              = ETH_DATA_LEN;
    ds->ntxqueue         = 1;
    ds->nrxqueue         = 1;
    ds->automask         = 1;
    ds->nintr            = 1;
    ds->ictrl            = ICTRL_DISABLE_ALL;
    ds->modlevel[0]      = IMOD_ADAPTIVE;

    v->tx_prod = v->tx_cons = v->tx_busy = 0;
    v->tx_gen                            = TX_GEN;
    v->txc_next = v->rxc_next = 0;
    v->txc_gen                = TXC_GEN;
    v->rxc_gen                = RXC_GEN;
    v->in_frame               = false;

    for(unsigned ring = 0; ring < 2; ring++)
    {
        v->rx_gen[ring]  = RX_GEN;
        v->rx_fill[ring] = 0;

        for(unsigned i = 0; i < (ring ? RX2_SLOTS : RX1_SLOTS); i++) rx_give(v, ring, i);

        // The whole ring is given: the fill point is back at its start, in the next generation.
        v->rx_gen[ring] ^= RX_GEN;
    }

    wmb();

    u64 address = dma_of(v, ds);

    w1(v, BAR1_DSL, (u32)address);
    w1(v, BAR1_DSH, (u32)(address >> 32));
}

static void check_link(struct vmxnet3 *v)
{
    u32  status = command(v, CMD_GET_LINK);
    bool up     = status & 1;

    if(up && !netif_carrier_ok(v->netdev))
    {
        netdev_info(v->netdev, "link up at %u Mbit/s", status >> 16);
        netif_carrier_on(v->netdev);
    }
    else if(!up && netif_carrier_ok(v->netdev))
        netif_carrier_off(v->netdev);
}

static void set_rx_mode(struct vmxnet3 *v)
{
    // Every multicast group passes: the stack sorts them out.
    u32 mode = RXMODE_UCAST | RXMODE_BCAST | RXMODE_MCAST | RXMODE_ALLMULTI;

    if(v->netdev->flags & IFF_PROMISC) mode |= RXMODE_PROMISC;

    v->shared->ds.mcast_tablelen = 0;
    command(v, CMD_SET_FILTER);
    v->shared->ds.rxmode = mode;
    wmb();
    command(v, CMD_SET_RXMODE);
}

/** The device's events: the link, and queue errors, after which it is started again. */
static bool handle_events(struct vmxnet3 *v)
{
    u32 event = READ_ONCE(v->shared->ds.event);

    if(!event) return false;

    w1(v, BAR1_EVENT, event);

    if(event & EVENT_LINK) check_link(v);

    if(event & (EVENT_TQERROR | EVENT_RQERROR))
    {
        command(v, CMD_GET_STATUS);
        netdev_err(v->netdev, "queue error: transmit %x, receive %x", v->shared->txq.error, v->shared->rxq.error);
        return true;
    }

    return false;
}

static void reclaim_tx(struct vmxnet3 *v)
{
    while(v->tx_busy)
    {
        struct txcompdesc *c = &v->shared->txc[v->txc_next];

        if((le32_to_cpu(READ_ONCE(c->word3)) & TXC_GEN) != v->txc_gen) break;

        rmb();

        if(++v->txc_next == TX_SLOTS)
        {
            v->txc_next = 0;
            v->txc_gen ^= TXC_GEN;
        }

        // One descriptor a frame: the completion names it.
        unsigned eop = le32_to_cpu(c->word0) & TXC_EOPIDX;

        v->netdev->stats.tx_packets++;
        v->netdev->stats.tx_bytes += le32_to_cpu(v->shared->tx[eop].word2) & TX_LEN_MASK;
        v->tx_cons = (eop + 1) % TX_SLOTS;
        v->tx_busy--;
    }

    if(netif_queue_stopped(v->netdev) && v->tx_busy < TX_SLOTS - 1) netif_wake_queue(v->netdev);
}

static int vmxnet3_poll(struct napi_struct *napi, int budget)
{
    struct vmxnet3 *v         = container_of(napi, struct vmxnet3, napi);
    int             done      = 0;
    bool            refill[2] = {false, false};

    if(handle_events(v))
    {
        // A stopped queue: start the device again.
        command(v, CMD_DISABLE);
        init_shared(v);
        command(v, CMD_ENABLE);
        set_rx_mode(v);
        w0(v, BAR0_IMASK(0), 0);
        napi_complete_done(napi, 0);
        return 0;
    }

    reclaim_tx(v);

    while(done < budget)
    {
        struct rxcompdesc *c = &v->shared->rxc[v->rxc_next];

        if((le32_to_cpu(READ_ONCE(c->word3)) & RXC_GEN) != v->rxc_gen) break;

        rmb();

        if(++v->rxc_next == RX1_SLOTS + RX2_SLOTS)
        {
            v->rxc_next = 0;
            v->rxc_gen ^= RXC_GEN;
        }

        u32      word0  = le32_to_cpu(c->word0);
        u32      word2  = le32_to_cpu(c->word2);
        unsigned slot   = word0 & RXC_IDX;
        unsigned ring   = ((word0 >> RXC_QID_SHIFT) & RXC_QID) < 1 ? 0 : 1;
        unsigned length = word2 & RXC_LEN;
        bool     whole  = (word0 & (RXC_SOP | RXC_EOP)) == (RXC_SOP | RXC_EOP);

        if(word0 & RXC_SOP) v->in_frame = !(word0 & RXC_EOP);

        if(!whole || (word2 & RXC_ERROR) || length < ETH_HLEN || length > BUFFER)
        {
            if(!(word0 & RXC_EOP) || (word2 & RXC_ERROR) || whole) v->netdev->stats.rx_errors++;

            if(word0 & RXC_EOP) v->in_frame = false;
        }
        else
        {
            struct sk_buff *skb = netdev_alloc_skb_ip_align(v->netdev, length);

            if(skb)
            {
                skb_put_data(skb, rx_buffer(v, ring, slot), length);
                skb->protocol = eth_type_trans(skb, v->netdev);
                v->netdev->stats.rx_packets++;
                v->netdev->stats.rx_bytes += length;
                napi_gro_receive(napi, skb);
            }
            else
                v->netdev->stats.rx_dropped++;
        }

        // The device takes its descriptors in order: give this one back at the ring's fill point.
        unsigned slots = ring ? RX2_SLOTS : RX1_SLOTS;

        rx_give(v, ring, v->rx_fill[ring]);

        if(++v->rx_fill[ring] == slots)
        {
            v->rx_fill[ring] = 0;
            v->rx_gen[ring] ^= RX_GEN;
        }

        refill[ring] = true;
        done++;
    }

    if(v->shared->rxq.update_rxhead)
    {
        if(refill[0]) w0(v, BAR0_RXH1, v->rx_fill[0]);
        if(refill[1]) w0(v, BAR0_RXH2, v->rx_fill[1]);
    }

    if(done < budget)
    {
        napi_complete_done(napi, done);
        w0(v, BAR0_IMASK(0), 0);
    }

    return done;
}

static irqreturn_t vmxnet3_interrupt(int irq, void *context)
{
    struct vmxnet3 *v = context;
    (void)irq;

    // A legacy or polled interrupt says whether it is the device's; MSI-X and MSI are always.
    if(!v->pdev->msix_enabled && !v->pdev->msi_enabled && !r1(v, BAR1_INTR)) return IRQ_NONE;

    w0(v, BAR0_IMASK(0), 1);
    napi_schedule(&v->napi);
    return IRQ_HANDLED;
}

static netdev_tx_t vmxnet3_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct vmxnet3 *v = netdev_priv(netdev);

    reclaim_tx(v);

    if(skb->len > BUFFER)
    {
        netdev->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }

    if(v->tx_busy >= TX_SLOTS - 1)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    unsigned       slot = v->tx_prod;
    struct txdesc *d    = &v->shared->tx[slot];

    memcpy(v->shared->tx_buffers[slot], skb->data, skb->len);
    d->address = cpu_to_le64(dma_of(v, v->shared->tx_buffers[slot]));
    d->word3   = cpu_to_le32(TX_EOP | TX_COMPREQ);
    dma_wmb();

    // The generation bit hands the descriptor to the device.
    WRITE_ONCE(d->word2, cpu_to_le32(skb->len | v->tx_gen));
    dev_consume_skb_any(skb);
    wmb();

    if(++v->tx_prod == TX_SLOTS)
    {
        v->tx_prod = 0;
        v->tx_gen ^= TX_GEN;
    }

    v->tx_busy++;
    w0(v, BAR0_TXH, v->tx_prod);

    if(v->tx_busy >= TX_SLOTS - 1) netif_stop_queue(netdev);

    return NETDEV_TX_OK;
}

static void vmxnet3_set_rx_mode(struct net_device *netdev)
{
    struct vmxnet3 *v = netdev_priv(netdev);

    if(netif_running(netdev)) set_rx_mode(v);
}

static int vmxnet3_open(struct net_device *netdev)
{
    struct vmxnet3 *v = netdev_priv(netdev);

    init_shared(v);
    w0(v, BAR0_RXH1, 0);
    w0(v, BAR0_RXH2, 0);

    if(command(v, CMD_ENABLE))
    {
        netdev_err(netdev, "the device does not start");
        return -EIO;
    }

    set_rx_mode(v);
    v->shared->ds.ictrl &= ~ICTRL_DISABLE_ALL;
    napi_enable(&v->napi);
    netif_start_queue(netdev);
    w0(v, BAR0_IMASK(0), 0);
    check_link(v);
    return 0;
}

static int vmxnet3_stop(struct net_device *netdev)
{
    struct vmxnet3 *v = netdev_priv(netdev);

    v->shared->ds.ictrl |= ICTRL_DISABLE_ALL;
    w0(v, BAR0_IMASK(0), 1);
    command(v, CMD_DISABLE);
    netif_stop_queue(netdev);
    napi_disable(&v->napi);
    netif_carrier_off(netdev);
    return 0;
}

static const struct net_device_ops vmxnet3_ops = {
    .ndo_open        = vmxnet3_open,
    .ndo_stop        = vmxnet3_stop,
    .ndo_start_xmit  = vmxnet3_xmit,
    .ndo_set_rx_mode = vmxnet3_set_rx_mode,
};

static int vmxnet3_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    (void)id;

    if(pci_enable_device(pdev)) return -ENODEV;

    pci_set_master(pdev);

    struct net_device *netdev = alloc_etherdev(sizeof(struct vmxnet3));

    if(!netdev) return -ENOMEM;

    struct vmxnet3 *v = netdev_priv(netdev);
    int             r = -ENODEV;
    u8              mac[ETH_ALEN];

    v->pdev   = pdev;
    v->netdev = netdev;
    SET_NETDEV_DEV(netdev, &pdev->dev);
    pci_set_drvdata(pdev, v);

    v->bar0 = pci_iomap(pdev, 0, 0x1000);
    v->bar1 = pci_iomap(pdev, 1, 0x1000);

    if(!v->bar0 || !v->bar1) goto fail;

    // Revision 1 of the device and of UPT, which every vmxnet3 has.
    if(!(r1(v, BAR1_VRRS) & 1) || !(r1(v, BAR1_UVRS) & 1))
    {
        dev_err(&pdev->dev, "no revision 1 of the device (%x) or UPT (%x)", r1(v, BAR1_VRRS), r1(v, BAR1_UVRS));
        goto fail;
    }

    w1(v, BAR1_VRRS, 1);
    w1(v, BAR1_UVRS, 1);
    command(v, CMD_RESET);

    u32 low  = command(v, CMD_GET_MACL);
    u32 high = command(v, CMD_GET_MACH);

    for(int i = 0; i < 4; i++) mac[i] = (u8)(low >> (8 * i));

    mac[4] = (u8)high;
    mac[5] = (u8)(high >> 8);

    if(is_valid_ether_addr(mac))
        eth_hw_addr_set(netdev, mac);
    else
        eth_hw_addr_random(netdev);

    r         = -ENOMEM;
    v->shared = dma_alloc_coherent(&pdev->dev, sizeof(struct shared), &v->shared_dma, GFP_KERNEL);

    if(!v->shared) goto fail;

    if((r = request_irq(pdev->irq, vmxnet3_interrupt, IRQF_SHARED, DRV_NAME, v)) < 0) goto fail;

    netdev->netdev_ops = &vmxnet3_ops;
    netdev->dos64_card = "VMware vmxnet3";
    netif_napi_add(netdev, &v->napi, vmxnet3_poll);
    netif_carrier_off(netdev);

    if((r = register_netdev(netdev)) < 0)
    {
        free_irq(pdev->irq, v);
        goto fail;
    }

    return 0;

fail:
    if(v->shared) dma_free_coherent(&pdev->dev, sizeof(struct shared), v->shared, v->shared_dma);

    free_netdev(netdev);
    return r;
}

static void vmxnet3_remove(struct pci_dev *pdev)
{
    struct vmxnet3 *v = pci_get_drvdata(pdev);

    unregister_netdev(v->netdev);
    free_irq(pdev->irq, v);
    command(v, CMD_RESET);
    dma_free_coherent(&pdev->dev, sizeof(struct shared), v->shared, v->shared_dma);
    free_netdev(v->netdev);
}

static const struct pci_device_id vmxnet3_ids[] = {
    {PCI_DEVICE(0x15AD, 0x07B0)},  // VMware vmxnet3, QEMU's vmxnet3
    {0},
};

MODULE_DEVICE_TABLE(pci, vmxnet3_ids);

static struct pci_driver vmxnet3_driver = {
    .name     = DRV_NAME,
    .id_table = vmxnet3_ids,
    .probe    = vmxnet3_probe,
    .remove   = vmxnet3_remove,
};

module_pci_driver(vmxnet3_driver);