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
 * @file virtio_net.c
 * @brief VIRTIO.SYS: the virtio network card of QEMU and other virtual machines, through virtio 1.x's PCI transport.
 *
 * Written from the OASIS virtio 1.x specification, on DOS64's Linux driver interface (D128). One receive queue and
 * one transmit queue, split rings, a 12-byte virtio-net header before each frame and no offloads. The card's
 * structures are found through its PCI capabilities; legacy-only cards, without them, are not driven. With MSI-X
 * both queues share vector 0; otherwise the interrupt status is read, and the kernel may poll.
 */

#define DRV_NAME        "virtio_net"
#define DOS64_LINK_NAME "VIRTIO"

#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/pci.h>

/// The PCI transport (virtio 1.x, 4.1).

#define VIRTIO_PCI_CAP_COMMON_CFG 1
#define VIRTIO_PCI_CAP_NOTIFY_CFG 2
#define VIRTIO_PCI_CAP_ISR_CFG    3
#define VIRTIO_PCI_CAP_DEVICE_CFG 4

// struct virtio_pci_common_cfg.
#define COMMON_DFSELECT      0x00
#define COMMON_DF            0x04
#define COMMON_GFSELECT      0x08
#define COMMON_GF            0x0C
#define COMMON_MSIX          0x10
#define COMMON_NUMQ          0x12
#define COMMON_STATUS        0x14
#define COMMON_CFGGENERATION 0x15
#define COMMON_Q_SELECT      0x16
#define COMMON_Q_SIZE        0x18
#define COMMON_Q_MSIX        0x1A
#define COMMON_Q_ENABLE      0x1C
#define COMMON_Q_NOFF        0x1E
#define COMMON_Q_DESCLO      0x20
#define COMMON_Q_DESCHI      0x24
#define COMMON_Q_AVAILLO     0x28
#define COMMON_Q_AVAILHI     0x2C
#define COMMON_Q_USEDLO      0x30
#define COMMON_Q_USEDHI      0x34

#define STATUS_ACKNOWLEDGE 1
#define STATUS_DRIVER      2
#define STATUS_DRIVER_OK   4
#define STATUS_FEATURES_OK 8
#define STATUS_FAILED      128

#define VIRTIO_MSI_NO_VECTOR 0xFFFF

#define VIRTIO_NET_F_MAC    5
#define VIRTIO_NET_F_STATUS 16
#define VIRTIO_F_VERSION_1  32

#define VIRTIO_NET_S_LINK_UP 1

/// Split virtqueues (2.7).

#define VRING_DESC_F_NEXT          1
#define VRING_DESC_F_WRITE         2
#define VRING_AVAIL_F_NO_INTERRUPT 1

struct vring_desc
{
    __le64 addr;
    __le32 len;
    __le16 flags;
    __le16 next;
};

struct vring_used_elem
{
    __le32 id;
    __le32 len;
};

#define QUEUE_MAX   256
#define RX_QUEUE    0
#define TX_QUEUE    1
#define HEADER_SIZE 12  ///< struct virtio_net_hdr with num_buffers, as VERSION_1 has it.
#define RX_BUFFER   (HEADER_SIZE + ETH_HLEN + VLAN_HLEN + ETH_DATA_LEN)

struct virtqueue
{
    u16                index;
    u16                size;
    struct vring_desc *desc;
    __le16            *avail;  ///< flags, idx, ring[size], used_event.
    __le16            *used;   ///< flags, idx, then the elements.
    dma_addr_t         desc_dma, avail_dma, used_dma;
    u16                avail_idx;  ///< The next avail index to publish.
    u16                last_used;
    u16                free_count;
    u16                free_head;
    struct sk_buff    *skbs[QUEUE_MAX];
    void __iomem      *notify;
};

struct virtnet
{
    struct pci_dev    *pdev;
    struct net_device *netdev;
    struct napi_struct napi;
    void __iomem      *common;
    void __iomem      *isr;
    void __iomem      *device;
    void __iomem      *notify_base;
    u32                notify_multiplier;
    u64                features;
    struct virtqueue   rx, tx;
    struct timer_list  link_timer;
};

static inline struct vring_used_elem *used_ring(struct virtqueue *q)
{ return (struct vring_used_elem *)((u8 *)q->used + 4); }

static inline u16 used_idx(struct virtqueue *q) { return le16_to_cpu(READ_ONCE(q->used[1])); }

/** Finds the virtio capability of @p type and maps its structure; NULL when there is none. */
static void __iomem *map_capability(struct virtnet *vi, u8 type, u32 *notify_multiplier)
{
    struct pci_dev *pdev = vi->pdev;

    for(u8 cap = pci_find_capability(pdev, PCI_CAP_ID_VNDR); cap;
        cap    = pci_find_next_capability(pdev, cap, PCI_CAP_ID_VNDR))
    {
        u8  cfg_type, bar;
        u32 offset, length;

        pci_read_config_byte(pdev, cap + 3, &cfg_type);
        pci_read_config_byte(pdev, cap + 4, &bar);
        pci_read_config_dword(pdev, cap + 8, &offset);
        pci_read_config_dword(pdev, cap + 12, &length);

        if(cfg_type != type || bar > 5 || pci_resource_len(pdev, bar) == 0) continue;

        if(notify_multiplier) pci_read_config_dword(pdev, cap + 16, notify_multiplier);

        return pci_iomap_range(pdev, bar, offset, length);
    }

    return NULL;
}

static void set_status(struct virtnet *vi, u8 status) { iowrite8(status, vi->common + COMMON_STATUS); }

static u8 get_status(struct virtnet *vi) { return ioread8(vi->common + COMMON_STATUS); }

static void write64_split(void __iomem *low, u64 value)
{
    iowrite32(lower_32_bits(value), low);
    iowrite32(upper_32_bits(value), (u8 __iomem *)low + 4);
}

static int setup_queue(struct virtnet *vi, struct virtqueue *q, u16 index)
{
    struct device *dev = &vi->pdev->dev;

    iowrite16(index, vi->common + COMMON_Q_SELECT);

    u16 size = ioread16(vi->common + COMMON_Q_SIZE);

    if(size == 0) return -ENODEV;

    if(size > QUEUE_MAX) size = QUEUE_MAX;

    q->index = index;
    q->size  = size;
    q->desc  = dma_alloc_coherent(dev, sizeof(struct vring_desc) * size, &q->desc_dma, GFP_KERNEL);
    q->avail = dma_alloc_coherent(dev, 6 + 2 * size, &q->avail_dma, GFP_KERNEL);
    q->used  = dma_alloc_coherent(dev, 6 + sizeof(struct vring_used_elem) * size, &q->used_dma, GFP_KERNEL);

    if(!q->desc || !q->avail || !q->used) return -ENOMEM;

    // Free descriptors are chained through next.
    for(u16 i = 0; i < size; i++) q->desc[i].next = cpu_to_le16((u16)(i + 1));

    q->free_head  = 0;
    q->free_count = size;

    iowrite16(size, vi->common + COMMON_Q_SIZE);
    iowrite16(vi->pdev->msix_enabled ? 0 : VIRTIO_MSI_NO_VECTOR, vi->common + COMMON_Q_MSIX);

    if(vi->pdev->msix_enabled && ioread16(vi->common + COMMON_Q_MSIX) != 0)
        dev_warn(dev, "queue %u refused MSI-X vector 0", index);

    write64_split(vi->common + COMMON_Q_DESCLO, q->desc_dma);
    write64_split(vi->common + COMMON_Q_AVAILLO, q->avail_dma);
    write64_split(vi->common + COMMON_Q_USEDLO, q->used_dma);

    q->notify = (u8 __iomem *)vi->notify_base + ioread16(vi->common + COMMON_Q_NOFF) * vi->notify_multiplier;

    iowrite16(1, vi->common + COMMON_Q_ENABLE);
    return 0;
}

/** Puts one buffer in @p q's available ring: false when no descriptor is free. */
static bool add_buffer(struct virtqueue *q, struct sk_buff *skb, dma_addr_t address, u32 length, bool device_writes)
{
    if(q->free_count == 0) return false;

    u16 id = q->free_head;

    q->free_head = le16_to_cpu(q->desc[id].next);
    q->free_count--;

    q->desc[id].addr  = cpu_to_le64(address);
    q->desc[id].len   = cpu_to_le32(length);
    q->desc[id].flags = cpu_to_le16(device_writes ? VRING_DESC_F_WRITE : 0);
    q->skbs[id]       = skb;

    q->avail[2 + q->avail_idx % q->size] = cpu_to_le16(id);
    q->avail_idx++;
    return true;
}

/** Publishes what add_buffer() put in, and tells the card. */
static void kick(struct virtqueue *q)
{
    virt_wmb();
    WRITE_ONCE(q->avail[1], cpu_to_le16(q->avail_idx));
    virt_mb();
    iowrite16(q->index, q->notify);
}

static void free_descriptor(struct virtqueue *q, u16 id)
{
    q->skbs[id]      = NULL;
    q->desc[id].next = cpu_to_le16(q->free_head);
    q->free_head     = id;
    q->free_count++;
}

/** Gives the card receive buffers while descriptors are free. */
static int refill(struct virtnet *vi)
{
    struct virtqueue *q     = &vi->rx;
    int               added = 0;

    while(q->free_count)
    {
        struct sk_buff *skb = netdev_alloc_skb(vi->netdev, RX_BUFFER);

        if(!skb) break;

        if(!add_buffer(q, skb, dma_map_single(&vi->pdev->dev, skb->data, RX_BUFFER, DMA_FROM_DEVICE), RX_BUFFER, true))
        {
            kfree_skb(skb);
            break;
        }

        added++;
    }

    if(added) kick(q);

    return added;
}

/** Frees the transmitted frames, and wakes the queue when it had stopped. */
static void reclaim_tx(struct virtnet *vi)
{
    struct virtqueue *q = &vi->tx;

    while(q->last_used != used_idx(q))
    {
        virt_rmb();

        struct vring_used_elem *e  = &used_ring(q)[q->last_used % q->size];
        u16                     id = (u16)le32_to_cpu(e->id);

        if(id < q->size && q->skbs[id])
        {
            vi->netdev->stats.tx_packets++;
            vi->netdev->stats.tx_bytes += q->skbs[id]->len - HEADER_SIZE;
            dev_consume_skb_any(q->skbs[id]);
            free_descriptor(q, id);
        }

        q->last_used++;
    }

    if(netif_queue_stopped(vi->netdev) && q->free_count) netif_wake_queue(vi->netdev);
}

static int virtnet_poll(struct napi_struct *napi, int budget)
{
    struct virtnet   *vi   = container_of(napi, struct virtnet, napi);
    struct virtqueue *q    = &vi->rx;
    int               done = 0;

    reclaim_tx(vi);

    while(done < budget && q->last_used != used_idx(q))
    {
        virt_rmb();

        struct vring_used_elem *e      = &used_ring(q)[q->last_used % q->size];
        u16                     id     = (u16)le32_to_cpu(e->id);
        u32                     length = le32_to_cpu(e->len);

        q->last_used++;

        if(id >= q->size || !q->skbs[id]) continue;

        struct sk_buff *skb = q->skbs[id];

        free_descriptor(q, id);

        if(length <= HEADER_SIZE + ETH_HLEN || length > RX_BUFFER)
        {
            vi->netdev->stats.rx_length_errors++;
            kfree_skb(skb);
            continue;
        }

        skb_put(skb, length);
        skb_pull(skb, HEADER_SIZE);
        skb->protocol = eth_type_trans(skb, vi->netdev);
        vi->netdev->stats.rx_packets++;
        vi->netdev->stats.rx_bytes += skb->len;
        napi_gro_receive(napi, skb);
        done++;
    }

    refill(vi);

    if(done < budget) napi_complete_done(napi, done);

    return done;
}

static irqreturn_t virtnet_interrupt(int irq, void *context)
{
    struct virtnet *vi = context;
    (void)irq;

    // Reading the status acknowledges it; with MSI-X there is none to read.
    u8 isr = vi->pdev->msix_enabled ? 1 : ioread8(vi->isr);

    if(!isr && vi->rx.last_used == used_idx(&vi->rx) && vi->tx.last_used == used_idx(&vi->tx)) return IRQ_NONE;

    napi_schedule(&vi->napi);
    return IRQ_HANDLED;
}

static void update_link(struct virtnet *vi)
{
    bool up = true;

    if(vi->features & BIT_ULL(VIRTIO_NET_F_STATUS)) up = ioread16((u8 __iomem *)vi->device + 6) & VIRTIO_NET_S_LINK_UP;

    if(up && !netif_carrier_ok(vi->netdev))
        netif_carrier_on(vi->netdev);
    else if(!up && netif_carrier_ok(vi->netdev))
        netif_carrier_off(vi->netdev);
}

static void link_timer(struct timer_list *timer)
{
    struct virtnet *vi = from_timer(vi, timer, link_timer);

    update_link(vi);

    if(netif_running(vi->netdev)) mod_timer(&vi->link_timer, jiffies + HZ);
}

static netdev_tx_t virtnet_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct virtnet   *vi = netdev_priv(netdev);
    struct virtqueue *q  = &vi->tx;

    reclaim_tx(vi);

    if(skb_headroom(skb) < HEADER_SIZE || q->free_count == 0)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    memset(skb_push(skb, HEADER_SIZE), 0, HEADER_SIZE);
    add_buffer(q, skb, dma_map_single(&vi->pdev->dev, skb->data, skb->len, DMA_TO_DEVICE), skb->len, false);
    kick(q);

    if(q->free_count == 0) netif_stop_queue(netdev);

    return NETDEV_TX_OK;
}

static int virtnet_open(struct net_device *netdev)
{
    struct virtnet *vi = netdev_priv(netdev);

    napi_enable(&vi->napi);
    refill(vi);
    netif_start_queue(netdev);
    update_link(vi);
    timer_setup(&vi->link_timer, link_timer, 0);
    mod_timer(&vi->link_timer, jiffies + HZ);
    return 0;
}

static int virtnet_stop(struct net_device *netdev)
{
    struct virtnet *vi = netdev_priv(netdev);

    del_timer_sync(&vi->link_timer);
    netif_stop_queue(netdev);
    napi_disable(&vi->napi);
    return 0;
}

static const struct net_device_ops virtnet_ops = {
    .ndo_open       = virtnet_open,
    .ndo_stop       = virtnet_stop,
    .ndo_start_xmit = virtnet_xmit,
};

static int virtnet_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    (void)id;

    struct net_device *netdev = alloc_etherdev(sizeof(struct virtnet));

    if(!netdev) return -ENOMEM;

    struct virtnet *vi = netdev_priv(netdev);
    int             r  = -ENODEV;

    vi->pdev   = pdev;
    vi->netdev = netdev;
    SET_NETDEV_DEV(netdev, &pdev->dev);
    pci_set_drvdata(pdev, vi);

    if(pci_enable_device(pdev)) goto fail;

    pci_set_master(pdev);

    vi->common      = map_capability(vi, VIRTIO_PCI_CAP_COMMON_CFG, NULL);
    vi->isr         = map_capability(vi, VIRTIO_PCI_CAP_ISR_CFG, NULL);
    vi->device      = map_capability(vi, VIRTIO_PCI_CAP_DEVICE_CFG, NULL);
    vi->notify_base = map_capability(vi, VIRTIO_PCI_CAP_NOTIFY_CFG, &vi->notify_multiplier);

    if(!vi->common || !vi->isr || !vi->notify_base)
    {
        dev_err(&pdev->dev, "no virtio 1.x structures: a legacy-only card");
        goto fail;
    }

    // Reset, then tell the card it is found and driven.
    set_status(vi, 0);

    for(int i = 0; i < 1000 && get_status(vi); i++) udelay(100);

    set_status(vi, STATUS_ACKNOWLEDGE);
    set_status(vi, STATUS_ACKNOWLEDGE | STATUS_DRIVER);

    iowrite32(0, vi->common + COMMON_DFSELECT);
    u64 offered = ioread32(vi->common + COMMON_DF);
    iowrite32(1, vi->common + COMMON_DFSELECT);
    offered |= (u64)ioread32(vi->common + COMMON_DF) << 32;

    vi->features = offered & (BIT_ULL(VIRTIO_F_VERSION_1) | BIT_ULL(VIRTIO_NET_F_MAC) | BIT_ULL(VIRTIO_NET_F_STATUS));

    if(!(vi->features & BIT_ULL(VIRTIO_F_VERSION_1)))
    {
        dev_err(&pdev->dev, "the card does not offer virtio 1.x");
        goto failed_status;
    }

    iowrite32(0, vi->common + COMMON_GFSELECT);
    iowrite32(lower_32_bits(vi->features), vi->common + COMMON_GF);
    iowrite32(1, vi->common + COMMON_GFSELECT);
    iowrite32(upper_32_bits(vi->features), vi->common + COMMON_GF);
    set_status(vi, STATUS_ACKNOWLEDGE | STATUS_DRIVER | STATUS_FEATURES_OK);

    if(!(get_status(vi) & STATUS_FEATURES_OK))
    {
        dev_err(&pdev->dev, "the card refused the features");
        goto failed_status;
    }

    // Interrupts first: with MSI-X the queues are given its vector.
    if(request_irq(pdev->irq, virtnet_interrupt, IRQF_SHARED, DRV_NAME, vi)) goto failed_status;

    iowrite16(pdev->msix_enabled ? 0 : VIRTIO_MSI_NO_VECTOR, vi->common + COMMON_MSIX);

    if((r = setup_queue(vi, &vi->rx, RX_QUEUE)) < 0 || (r = setup_queue(vi, &vi->tx, TX_QUEUE)) < 0)
    {
        dev_err(&pdev->dev, "cannot set its queues up");
        goto failed_irq;
    }

    if(vi->features & BIT_ULL(VIRTIO_NET_F_MAC) && vi->device)
    {
        u8 mac[ETH_ALEN];

        for(int i = 0; i < ETH_ALEN; i++) mac[i] = ioread8((u8 __iomem *)vi->device + i);

        eth_hw_addr_set(netdev, mac);
    }
    else
        eth_hw_addr_random(netdev);

    set_status(vi, STATUS_ACKNOWLEDGE | STATUS_DRIVER | STATUS_FEATURES_OK | STATUS_DRIVER_OK);

    netdev->netdev_ops = &virtnet_ops;
    netif_napi_add(netdev, &vi->napi, virtnet_poll);
    netif_carrier_off(netdev);

    netdev->dos64_card = "virtio network card";

    if((r = register_netdev(netdev)) < 0) goto failed_reset;

    dev_info(&pdev->dev, "virtio network card %s, queues of %u and %u", netdev->name, vi->rx.size, vi->tx.size);
    return 0;

failed_reset:
    set_status(vi, 0);
failed_irq:
    free_irq(pdev->irq, vi);
failed_status:
    set_status(vi, STATUS_FAILED);
    r = r < 0 ? r : -ENODEV;
fail:
    free_netdev(netdev);
    return r;
}

static void virtnet_remove(struct pci_dev *pdev)
{
    struct virtnet *vi = pci_get_drvdata(pdev);

    unregister_netdev(vi->netdev);
    set_status(vi, 0);
    free_irq(pdev->irq, vi);
    free_netdev(vi->netdev);
}

static const struct pci_device_id virtnet_ids[] = {
    {PCI_DEVICE(PCI_VENDOR_ID_REDHAT_QUMRANET, 0x1000)},  // Transitional.
    {PCI_DEVICE(PCI_VENDOR_ID_REDHAT_QUMRANET, 0x1041)},  // virtio 1.x only.
    {0},
};

static struct pci_driver virtnet_driver = {
    .name     = DRV_NAME,
    .id_table = virtnet_ids,
    .probe    = virtnet_probe,
    .remove   = virtnet_remove,
};

module_pci_driver(virtnet_driver);