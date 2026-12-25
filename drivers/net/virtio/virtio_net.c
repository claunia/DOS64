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
 * @brief VIRTIO.SYS: the virtio network card of QEMU and other virtual machines, through virtio 1.x's PCI transport
 * and through virtio-mmio.
 *
 * Written from the OASIS virtio 1.x specification, on DOS64's Linux driver interface (D128). One receive queue and
 * one transmit queue, split rings, a virtio-net header before each frame and no offloads. A PCI card's structures
 * are found through its PCI capabilities; legacy-only PCI cards, without them, are not driven. With MSI-X both queues
 * share vector 0; otherwise the interrupt status is read, and the kernel may poll.
 *
 * virtio-mmio devices, such as those of QEMU's microvm, are the ACPI namespace's LNRO0005 devices, whose registers are
 * their _CRS's memory. Version 2 is virtio 1.x, with its 12-byte header; version 1, the legacy one microvm gives by
 * default, has 32 feature bits, no FEATURES_OK, each queue in one block whose used ring starts on a page, given by
 * its page number, and a 10-byte header. Their interrupt is the GSI their _CRS gives, with its trigger and polarity;
 * a device whose GSI cannot be routed is polled each millisecond, which the log and the announcement say.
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

/// The MMIO transport (virtio 1.x, 4.2).

#define MMIO_MAGIC            0x000
#define MMIO_VERSION          0x004
#define MMIO_DEVICE_ID        0x008
#define MMIO_DEVICE_FEATURES  0x010
#define MMIO_DEVICE_FSEL      0x014
#define MMIO_DRIVER_FEATURES  0x020
#define MMIO_DRIVER_FSEL      0x024
#define MMIO_GUEST_PAGE_SIZE  0x028  ///< Version 1.
#define MMIO_QUEUE_SEL        0x030
#define MMIO_QUEUE_NUM_MAX    0x034
#define MMIO_QUEUE_NUM        0x038
#define MMIO_QUEUE_ALIGN      0x03C  ///< Version 1.
#define MMIO_QUEUE_PFN        0x040  ///< Version 1.
#define MMIO_QUEUE_READY      0x044  ///< Version 2.
#define MMIO_QUEUE_NOTIFY     0x050
#define MMIO_INTERRUPT_STATUS 0x060
#define MMIO_INTERRUPT_ACK    0x064
#define MMIO_STATUS           0x070
#define MMIO_QUEUE_DESC       0x080
#define MMIO_QUEUE_DRIVER     0x090
#define MMIO_QUEUE_DEVICE     0x0A0
#define MMIO_CONFIG           0x100
#define MMIO_SIZE             0x200
#define MMIO_MAGIC_VALUE      0x74726976  ///< "virt"
#define MMIO_PAGE             4096
#define VIRTIO_ID_NET         1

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

#define QUEUE_MAX          256
#define RX_QUEUE           0
#define TX_QUEUE           1
#define HEADER_SIZE        12  ///< struct virtio_net_hdr with num_buffers, as VERSION_1 has it.
#define LEGACY_HEADER_SIZE 10  ///< Without num_buffers, as a legacy device has it.
#define RX_BUFFER          (HEADER_SIZE + ETH_HLEN + VLAN_HLEN + ETH_DATA_LEN)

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
    bool               notify32;  ///< MMIO's QueueNotify is 32 bits wide.
};

struct virtnet
{
    struct pci_dev    *pdev;      ///< The PCI card, or NULL for virtio-mmio.
    struct device     *dev;       ///< The PCI card's, or platform's.
    struct device      platform;  ///< A virtio-mmio device's.
    void __iomem      *mmio;      ///< A virtio-mmio device's registers.
    u32                mmio_version;
    bool               legacy;  ///< Version 1 virtio-mmio.
    unsigned           header;  ///< The virtio-net header's size.
    int                poll_timer;
    u8                 gsi_flags;  ///< A virtio-mmio device's interrupt's DOS64_ACPI_EDGE and DOS64_ACPI_ACTIVE_LOW.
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

static void set_status(struct virtnet *vi, u8 status)
{
    if(vi->mmio)
        iowrite32(status, (u8 __iomem *)vi->mmio + MMIO_STATUS);
    else
        iowrite8(status, vi->common + COMMON_STATUS);
}

static u8 get_status(struct virtnet *vi)
{ return vi->mmio ? (u8)ioread32((u8 __iomem *)vi->mmio + MMIO_STATUS) : ioread8(vi->common + COMMON_STATUS); }

static void write64_split(void __iomem *low, u64 value)
{
    iowrite32(lower_32_bits(value), low);
    iowrite32(upper_32_bits(value), (u8 __iomem *)low + 4);
}

static int setup_mmio_queue(struct virtnet *vi, struct virtqueue *q, u16 index);

static int setup_queue(struct virtnet *vi, struct virtqueue *q, u16 index)
{
    if(vi->mmio) return setup_mmio_queue(vi, q, index);

    struct device *dev = vi->dev;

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

/**
 * Sets queue @p index of a virtio-mmio device up: version 2 is told each ring's address; version 1 takes the three in
 * one block, the used ring on a page boundary, by its page number.
 */
static int setup_mmio_queue(struct virtnet *vi, struct virtqueue *q, u16 index)
{
    u8 __iomem *m = vi->mmio;

    iowrite32(index, m + MMIO_QUEUE_SEL);

    if(!vi->legacy && ioread32(m + MMIO_QUEUE_READY)) return -EBUSY;

    u32 size = ioread32(m + MMIO_QUEUE_NUM_MAX);

    if(size == 0) return -ENODEV;

    if(size > QUEUE_MAX) size = QUEUE_MAX;

    q->index = index;
    q->size  = (u16)size;

    size_t desc  = sizeof(struct vring_desc) * size;
    size_t avail = 6 + 2 * size;
    size_t used  = 6 + sizeof(struct vring_used_elem) * size;

    if(vi->legacy)
    {
        size_t     used_at = ALIGN(desc + avail, MMIO_PAGE);
        dma_addr_t block;
        u8        *ring = dma_alloc_coherent(vi->dev, used_at + used, &block, GFP_KERNEL);

        if(!ring) return -ENOMEM;

        q->desc      = (struct vring_desc *)ring;
        q->avail     = (__le16 *)(ring + desc);
        q->used      = (__le16 *)(ring + used_at);
        q->desc_dma  = block;
        q->avail_dma = block + desc;
        q->used_dma  = block + used_at;
    }
    else
    {
        q->desc  = dma_alloc_coherent(vi->dev, desc, &q->desc_dma, GFP_KERNEL);
        q->avail = dma_alloc_coherent(vi->dev, avail, &q->avail_dma, GFP_KERNEL);
        q->used  = dma_alloc_coherent(vi->dev, used, &q->used_dma, GFP_KERNEL);

        if(!q->desc || !q->avail || !q->used) return -ENOMEM;
    }

    for(u16 i = 0; i < size; i++) q->desc[i].next = cpu_to_le16((u16)(i + 1));

    q->free_head  = 0;
    q->free_count = (u16)size;
    q->notify     = m + MMIO_QUEUE_NOTIFY;
    q->notify32   = true;

    iowrite32(size, m + MMIO_QUEUE_NUM);

    if(vi->legacy)
    {
        iowrite32(MMIO_PAGE, m + MMIO_QUEUE_ALIGN);
        iowrite32((u32)(q->desc_dma / MMIO_PAGE), m + MMIO_QUEUE_PFN);
        return 0;
    }

    write64_split(m + MMIO_QUEUE_DESC, q->desc_dma);
    write64_split(m + MMIO_QUEUE_DRIVER, q->avail_dma);
    write64_split(m + MMIO_QUEUE_DEVICE, q->used_dma);
    iowrite32(1, m + MMIO_QUEUE_READY);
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

    if(q->notify32)
        iowrite32(q->index, q->notify);
    else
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

        if(!add_buffer(q, skb, dma_map_single(vi->dev, skb->data, RX_BUFFER, DMA_FROM_DEVICE), RX_BUFFER, true))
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
            vi->netdev->stats.tx_bytes += q->skbs[id]->len - vi->header;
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

        if(length <= vi->header + ETH_HLEN || length > RX_BUFFER)
        {
            vi->netdev->stats.rx_length_errors++;
            kfree_skb(skb);
            continue;
        }

        skb_put(skb, length);
        skb_pull(skb, vi->header);
        skb->protocol = eth_type_trans(skb, vi->netdev);
        vi->netdev->stats.rx_packets++;
        vi->netdev->stats.rx_bytes += skb->len;
        napi_gro_receive(napi, skb);
        done++;
    }

    refill(vi);

    // A frame that came after the loop looked had its interrupt find the poll still scheduled, and nothing else will
    // come for it: the card's interrupts are not masked meanwhile, as other cards' are, so the ring is looked at again.
    if(done < budget && napi_complete_done(napi, done) && q->last_used != used_idx(q)) napi_schedule(napi);

    return done;
}

static irqreturn_t virtnet_interrupt(int irq, void *context)
{
    struct virtnet *vi = context;
    (void)irq;

    // Reading the status acknowledges it on PCI, writing it back on MMIO; with MSI-X there is none to read.
    u32 isr;

    if(vi->mmio)
    {
        if((isr = ioread32((u8 __iomem *)vi->mmio + MMIO_INTERRUPT_STATUS)))
            iowrite32(isr, (u8 __iomem *)vi->mmio + MMIO_INTERRUPT_ACK);
    }
    else
        isr = vi->pdev->msix_enabled ? 1 : ioread8(vi->isr);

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

    if(skb_headroom(skb) < vi->header || q->free_count == 0)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    memset(skb_push(skb, vi->header), 0, vi->header);
    add_buffer(q, skb, dma_map_single(vi->dev, skb->data, skb->len, DMA_TO_DEVICE), skb->len, false);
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

/** The features the device offers: all 64 bits, or legacy MMIO's 32. */
static u64 offered_features(struct virtnet *vi)
{
    if(vi->mmio)
    {
        u8 __iomem *m = vi->mmio;

        iowrite32(0, m + MMIO_DEVICE_FSEL);
        u64 offered = ioread32(m + MMIO_DEVICE_FEATURES);

        if(vi->legacy) return offered;

        iowrite32(1, m + MMIO_DEVICE_FSEL);
        return offered | (u64)ioread32(m + MMIO_DEVICE_FEATURES) << 32;
    }

    iowrite32(0, vi->common + COMMON_DFSELECT);
    u64 offered = ioread32(vi->common + COMMON_DF);
    iowrite32(1, vi->common + COMMON_DFSELECT);
    return offered | (u64)ioread32(vi->common + COMMON_DF) << 32;
}

static void accept_features(struct virtnet *vi)
{
    if(vi->mmio)
    {
        u8 __iomem *m = vi->mmio;

        iowrite32(0, m + MMIO_DRIVER_FSEL);
        iowrite32(lower_32_bits(vi->features), m + MMIO_DRIVER_FEATURES);

        if(vi->legacy) return;

        iowrite32(1, m + MMIO_DRIVER_FSEL);
        iowrite32(upper_32_bits(vi->features), m + MMIO_DRIVER_FEATURES);
        return;
    }

    iowrite32(0, vi->common + COMMON_GFSELECT);
    iowrite32(lower_32_bits(vi->features), vi->common + COMMON_GF);
    iowrite32(1, vi->common + COMMON_GFSELECT);
    iowrite32(upper_32_bits(vi->features), vi->common + COMMON_GF);
}

static void poll_mmio(void *context) { virtnet_interrupt(0, context); }

/**
 * Brings the device up once its transport is mapped: features, interrupts or polling, queues, address, and the
 * interface. 0, or a negative error, the device left failed and the interface freed.
 */
static int virtnet_start(struct virtnet *vi)
{
    struct net_device *netdev = vi->netdev;
    int                r      = -ENODEV;
    bool               irq    = false;

    // Reset, then tell the card it is found and driven.
    set_status(vi, 0);

    for(int i = 0; i < 1000 && get_status(vi); i++) udelay(100);

    set_status(vi, STATUS_ACKNOWLEDGE);
    set_status(vi, STATUS_ACKNOWLEDGE | STATUS_DRIVER);

    u64 wanted =
        BIT_ULL(VIRTIO_NET_F_MAC) | BIT_ULL(VIRTIO_NET_F_STATUS) | (vi->legacy ? 0 : BIT_ULL(VIRTIO_F_VERSION_1));
    vi->features = offered_features(vi) & wanted;
    vi->header   = vi->legacy ? LEGACY_HEADER_SIZE : HEADER_SIZE;

    if(!vi->legacy && !(vi->features & BIT_ULL(VIRTIO_F_VERSION_1)))
    {
        dev_err(vi->dev, "the card does not offer virtio 1.x");
        goto failed_status;
    }

    accept_features(vi);

    // A legacy device has no FEATURES_OK: it takes what it is given.
    u8 status = STATUS_ACKNOWLEDGE | STATUS_DRIVER;

    if(!vi->legacy)
    {
        status |= STATUS_FEATURES_OK;
        set_status(vi, status);

        if(!(get_status(vi) & STATUS_FEATURES_OK))
        {
            dev_err(vi->dev, "the card refused the features");
            goto failed_status;
        }
    }

    if(vi->mmio)
    {
        if(vi->legacy) iowrite32(MMIO_PAGE, (u8 __iomem *)vi->mmio + MMIO_GUEST_PAGE_SIZE);
    }
    else
    {
        // Interrupts first: with MSI-X the queues are given its vector.
        if(request_irq(vi->pdev->irq, virtnet_interrupt, IRQF_SHARED, DRV_NAME, vi)) goto failed_status;

        irq = true;
        iowrite16(vi->pdev->msix_enabled ? 0 : VIRTIO_MSI_NO_VECTOR, vi->common + COMMON_MSIX);
    }

    if((r = setup_queue(vi, &vi->rx, RX_QUEUE)) < 0 || (r = setup_queue(vi, &vi->tx, TX_QUEUE)) < 0)
    {
        dev_err(vi->dev, "cannot set its queues up");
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

    set_status(vi, status | STATUS_DRIVER_OK);

    netdev->netdev_ops = &virtnet_ops;
    netif_napi_add(netdev, &vi->napi, virtnet_poll);
    netif_carrier_off(netdev);

    netdev->dos64_card = vi->mmio ? "virtio-mmio network device" : "virtio network card";

    // virtio-mmio's interrupt is its GSI; polling is what is left when it cannot be routed.
    vi->poll_timer = -1;

    if(vi->mmio && vi->platform.gsi >= 0 &&
       dos64k_gsi_interrupt((uint32_t)vi->platform.gsi, !(vi->gsi_flags & DOS64_ACPI_EDGE),
                            vi->gsi_flags & DOS64_ACPI_ACTIVE_LOW, poll_mmio, vi) < 0)
    {
        dev_warn(vi->dev, "GSI %lld cannot be routed: the device is polled", (long long)vi->platform.gsi);
        vi->platform.gsi = -1;
    }

    if(vi->mmio && vi->platform.gsi < 0 && (vi->poll_timer = dos64k_timer_add(1, poll_mmio, vi)) < 0)
    {
        r = -EBUSY;
        goto failed_reset;
    }

    if((r = register_netdev(netdev)) < 0)
    {
        if(vi->poll_timer >= 0) dos64k_timer_remove(vi->poll_timer);

        if(vi->mmio && vi->platform.gsi >= 0) dos64k_gsi_interrupt_free((uint32_t)vi->platform.gsi);

        goto failed_reset;
    }

    dev_info(vi->dev, "virtio network card %s, queues of %u and %u", netdev->name, vi->rx.size, vi->tx.size);
    return 0;

failed_reset:
    set_status(vi, 0);
failed_irq:
    if(irq) free_irq(vi->pdev->irq, vi);
failed_status:
    set_status(vi, STATUS_FAILED);
    r = r < 0 ? r : -ENODEV;
    free_netdev(netdev);
    return r;
}

static int virtnet_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    (void)id;

    struct net_device *netdev = alloc_etherdev(sizeof(struct virtnet));

    if(!netdev) return -ENOMEM;

    struct virtnet *vi = netdev_priv(netdev);

    vi->pdev   = pdev;
    vi->dev    = &pdev->dev;
    vi->netdev = netdev;
    SET_NETDEV_DEV(netdev, &pdev->dev);
    pci_set_drvdata(pdev, vi);

    if(pci_enable_device(pdev))
    {
        free_netdev(netdev);
        return -ENODEV;
    }

    pci_set_master(pdev);

    vi->common      = map_capability(vi, VIRTIO_PCI_CAP_COMMON_CFG, NULL);
    vi->isr         = map_capability(vi, VIRTIO_PCI_CAP_ISR_CFG, NULL);
    vi->device      = map_capability(vi, VIRTIO_PCI_CAP_DEVICE_CFG, NULL);
    vi->notify_base = map_capability(vi, VIRTIO_PCI_CAP_NOTIFY_CFG, &vi->notify_multiplier);

    if(!vi->common || !vi->isr || !vi->notify_base)
    {
        dev_err(&pdev->dev, "no virtio 1.x structures: a legacy-only card");
        free_netdev(netdev);
        return -ENODEV;
    }

    return virtnet_start(vi);
}

static void virtnet_remove(struct pci_dev *pdev)
{
    struct virtnet *vi = pci_get_drvdata(pdev);

    unregister_netdev(vi->netdev);
    set_status(vi, 0);
    free_irq(pdev->irq, vi);
    free_netdev(vi->netdev);
}

/** Takes a virtio-mmio network device the ACPI namespace describes: true when it is driven. */
static bool probe_mmio(const dos64_acpi_device *acpi)
{
    if(acpi->memory_count == 0 || acpi->memory_length[0] < MMIO_SIZE) return false;

    u8 __iomem *m = ioremap(acpi->memory[0], MMIO_SIZE);

    // Most of a machine's virtio-mmio slots are empty: device 0.
    if(!m || ioread32(m + MMIO_MAGIC) != MMIO_MAGIC_VALUE || ioread32(m + MMIO_DEVICE_ID) != VIRTIO_ID_NET)
        return false;

    u32 version = ioread32(m + MMIO_VERSION);

    if(version != 1 && version != 2)
    {
        dos64k_log(DRV_NAME ": %s: virtio-mmio version %u is not known", acpi->path, version);
        return false;
    }

    struct net_device *netdev = alloc_etherdev(sizeof(struct virtnet));

    if(!netdev) return false;

    struct virtnet *vi   = netdev_priv(netdev);
    char           *path = kzalloc(sizeof(acpi->path), GFP_KERNEL);

    if(!path)
    {
        free_netdev(netdev);
        return false;
    }

    memcpy(path, acpi->path, sizeof(acpi->path));
    vi->netdev             = netdev;
    vi->mmio               = m;
    vi->mmio_version       = version;
    vi->legacy             = version == 1;
    vi->device             = m + MMIO_CONFIG;
    vi->dev                = &vi->platform;
    vi->platform.name      = path;
    vi->platform.acpi      = path;
    vi->platform.mmio      = acpi->memory[0];
    vi->platform.mmio_size = MMIO_SIZE;
    vi->platform.gsi       = acpi->interrupt_count ? (s64)acpi->interrupts[0] : -1;
    vi->gsi_flags          = acpi->interrupt_flags[0];
    SET_NETDEV_DEV(netdev, &vi->platform);

    dos64k_log(DRV_NAME ": %s: virtio-mmio version %u network device at %llx", path, version,
               (unsigned long long)acpi->memory[0]);

    // On failure the interface is freed; the path stays, as small as it is.
    return virtnet_start(vi) == 0;
}

static const struct pci_device_id virtnet_ids[] = {
    {PCI_DEVICE(PCI_VENDOR_ID_REDHAT_QUMRANET, 0x1000)},  // Transitional.
    {PCI_DEVICE(PCI_VENDOR_ID_REDHAT_QUMRANET, 0x1041)},  // virtio 1.x only.
    {0},
};

MODULE_DEVICE_TABLE(pci, virtnet_ids);

static struct pci_driver virtnet_driver = {
    .name     = DRV_NAME,
    .id_table = virtnet_ids,
    .probe    = virtnet_probe,
    .remove   = virtnet_remove,
};

const char dos64_link_name[] = DOS64_LINK_NAME;

/** Takes the PCI cards, then the virtio-mmio devices the ACPI namespace describes. */
int DriverEntry(const dos64_driver_info *info)
{
    // ABI 8 brought the interrupts of ACPI's devices, which virtio-mmio's devices need.
    if(info->abi < 8)
    {
        dos64k_print("VIRTIO.SYS: needs a DOS64 kernel of driver ABI 8 or later; this one is of ABI %u", info->abi);
        return -DOS64_E_NOT_SUPPORTED;
    }

    if(!dos64_parse_arguments(info->arguments, NULL)) return -DOS64_E_INVALID_PARAMETER;

    int               cards = pci_register_driver(&virtnet_driver);
    dos64_acpi_device acpi;

    if(cards < 0) cards = 0;

    for(uint32_t i = 0; cards < 16 && dos64k_acpi_device("LNRO0005", i, &acpi); i++)
        if(probe_mmio(&acpi)) cards++;

    if(cards <= 0) dos64k_log("%s: no card found", DRV_NAME);

    return cards > 0 ? 0 : -DOS64_E_FILE_NOT_FOUND;
}