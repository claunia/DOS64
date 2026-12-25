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
 * @file tg3.c
 * @brief TG3.SYS: Broadcom's Tigon3 gigabit Ethernet controllers of the BCM5700 to BCM5704 generation.
 *
 * Written from Broadcom's BCM570X Programmer's Reference Guide, on DOS64's Linux driver interface (D128): Linux's tg3
 * is GPL-2.0-only, so it is not ported. The controller runs with its send rings in host memory (HOST_SENDBDS) and
 * descriptors in host order (word swap of non-frame data): one send ring of 64 descriptors, the standard receive
 * producer ring of 512 descriptors (511 posted) and its return ring, and a status block that the host coalescing
 * engine writes after every completion. The interrupt comes by MSI where the card has it (LEMU's cards do not), else,
 * or with /NOMSI, on the card's INTx line where the kernel routes it, else the kernel calls the handler every
 * millisecond: the handler masks it at interrupt mailbox 0, which takes the line down, and the poll unmasks it when it
 * is done and runs again for a status block written meanwhile, which the chip does not tell. Ring control blocks are
 * written through the memory window into the NIC's SRAM, only while the chip is set up. The address is the one the
 * bootcode leaves in SRAM's board data, else in MAC_ADDR_0. 1536-byte buffers frames are copied in and out of, no
 * offloads. Tested on LEMU's bcm5701 and bcm5704 only.
 */

#define DRV_NAME            "tg3"
#define DOS64_LINK_NAME     "TG3"
#define DOS64_LINK_SWITCHES tg3_switches
#define DOS64_LINK_ABI      19  ///< dos64k_pci_no_msi(), for /NOMSI.

#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/pci.h>

#include "tg3.h"

/// PCI configuration registers.
#define PCI_MISC_HOST_CTRL 0x68
#define PCI_MEM_WIN_BASE   0x7C

/// Registers.
#define REG_RX_STD_PROD        0x026C
#define REG_RX_RET_CONS        0x0284
#define REG_TX_HOST_PROD       0x0304
#define REG_MAC_MODE           0x0400
#define REG_MAC_STATUS         0x0404
#define REG_MAC_ADDR_HI        0x0410
#define REG_MAC_ADDR_LO        0x0414
#define REG_RX_MTU             0x043C
#define REG_MI_COM             0x044C
#define REG_MI_MODE            0x0454
#define REG_TX_MODE            0x045C
#define REG_RX_MODE            0x0468
#define REG_HASH0              0x0470
#define REG_RX_STD_RCB         0x2450
#define REG_RX_JUMBO_RCB       0x2440
#define REG_RX_MINI_RCB        0x2460
#define REG_HOSTCC_MODE        0x3C00
#define REG_HOSTCC_RX_TICKS    0x3C08
#define REG_HOSTCC_TX_TICKS    0x3C0C
#define REG_HOSTCC_RX_FRAMES   0x3C10
#define REG_HOSTCC_TX_FRAMES   0x3C14
#define REG_HOSTCC_STATS_TICKS 0x3C28
#define REG_HOSTCC_STATS_HI    0x3C30
#define REG_HOSTCC_STATS_LO    0x3C34
#define REG_HOSTCC_STATUS_HI   0x3C38
#define REG_HOSTCC_STATUS_LO   0x3C3C
#define REG_GRC_MODE           0x6800
#define REG_GRC_MISC_CFG       0x6804
#define REG_WINDOW             0x8000  ///< The memory window into the NIC's SRAM.

#define MAC_MODE_PORT_GMII 0x00000008
#define MI_COM_START       0x20000000
#define MI_COM_READ        0x08000000
#define MI_COM_WRITE       0x04000000
#define MI_COM_PHY_SHIFT   21
#define MI_COM_REG_SHIFT   16
#define PHY_ADDRESS        1
#define MII_BMCR           0
#define MII_BMSR           1
#define BMSR_LSTATUS       0x0004
#define BMCR_ANENABLE      0x1000
#define BMCR_ANRESTART     0x0200

#define MODE_ENABLE     0x00000002  ///< In every block's mode register.
#define RX_MODE_PROMISC 0x00000100
#define HOSTCC_MODE_NOW 0x00000008

#define GRC_MODE_WSWAP_NONFRAME 0x00000004
#define GRC_MODE_BSWAP_DATA     0x00000010
#define GRC_MODE_WSWAP_DATA     0x00000020
#define GRC_MODE_HOST_SENDBDS   0x00020000

#define GRC_MISC_CFG_CORE_RESET 0x00000001
#define GRC_MISC_CFG_PRESCALER  (65 << 1)  ///< A 1 us timer from the 66 MHz clock.

/// The NIC's SRAM.
#define SRAM_TX_RCB     0x0100
#define SRAM_RX_RET_RCB 0x0200
#define SRAM_FW_MAILBOX 0x0B50
#define SRAM_MAC_HI     0x0C14
#define SRAM_MAC_LO     0x0C18
#define FW_MAGIC        0x4B657654
#define MAC_SIGNATURE   0x484B

#define RCB_DISABLED 0x00000002

/// The functional blocks' mode registers, enabled in the order the guide gives.
static const u16 blocks[] = {
    0x4000,  // Memory arbiter
    0x4400,  // Buffer manager
    0x4800,  // Read DMA
    0x4C00,  // Write DMA
    0x2000,  // Receive list placement
    0x2400,  // Receive data and receive BD initiator
    0x2C00,  // Receive BD completion
    0x3000,  // Receive list initiator
    0x3400,  // Receive list selector
    0x3800,  // Mbuf cluster free
    0x0C00,  // Send data initiator
    0x1000,  // Send data completion
    0x1400,  // Send BD selector
    0x1800,  // Send BD initiator
    0x1C00,  // Send BD completion
};

/// Descriptors.
#define BD_END    0x0004
#define RXD_ERROR 0x0400

#define TX_SLOTS  64
#define RX_SLOTS  512
#define RX_POSTED (RX_SLOTS - 1)
#define RET_SLOTS 512
#define BUFFER    1536

struct tx_bd
{
    __le32 address_hi;
    __le32 address_lo;
    __le32 length_flags;  ///< The length above bit 16, the flags below.
    __le32 vlan;
};

struct rx_bd
{
    __le32 address_hi;
    __le32 address_lo;
    __le32 index_length;  ///< The descriptor's index above bit 16, the buffer's or frame's length below.
    __le32 flags;
    __le32 checksums;
    __le32 error_vlan;
    __le32 reserved;
    __le32 opaque;
};

/** The status block, as the host coalescing engine writes it with non-frame data in host order. */
struct status_block
{
    __le32 status;  ///< Bit 0: updated; bit 1: the link changed.
    __le32 tag;
    __le16 rx_jumbo_consumer;
    __le16 rx_std_consumer;
    __le16 rx_mini_consumer;
    __le16 reserved;

    struct
    {
        __le16 rx_producer;  ///< Of the return ring.
        __le16 tx_consumer;
    } index[16];
};

struct shared
{
    struct status_block status __attribute__((aligned(64)));
    struct tx_bd        tx[TX_SLOTS] __attribute__((aligned(64)));
    struct rx_bd        rx[RX_SLOTS];
    struct rx_bd        ret[RET_SLOTS];
    u8                  tx_buffers[TX_SLOTS][BUFFER];
    u8                  rx_buffers[RX_SLOTS][BUFFER];
};

struct tg3
{
    struct pci_dev    *pdev;
    struct net_device *netdev;
    struct napi_struct napi;
    void __iomem      *io;
    struct shared     *shared;
    dma_addr_t         shared_dma;
    unsigned           tx_next, tx_clean, tx_busy;
    unsigned           rx_std_prod, ret_cons;
};

static u32 r32(struct tg3 *t, unsigned reg) { return ioread32((u8 __iomem *)t->io + reg); }

static void w32(struct tg3 *t, unsigned reg, u32 v) { iowrite32(v, (u8 __iomem *)t->io + reg); }

/** Reads and writes the NIC's SRAM below 32 KiB, through the memory window with its base at 0. */
static u32 sram_read(struct tg3 *t, unsigned address) { return r32(t, REG_WINDOW + address); }

static void sram_write(struct tg3 *t, unsigned address, u32 v) { w32(t, REG_WINDOW + address, v); }

static u64 dma_of(struct tg3 *t, const void *pointer)
{ return t->shared_dma + (dma_addr_t)((const u8 *)pointer - (const u8 *)t->shared); }

static u16 phy_read(struct tg3 *t, unsigned reg)
{
    w32(t, REG_MI_COM, MI_COM_START | MI_COM_READ | PHY_ADDRESS << MI_COM_PHY_SHIFT | reg << MI_COM_REG_SHIFT);

    for(int i = 0; i < 5000 && (r32(t, REG_MI_COM) & MI_COM_START); i++) udelay(10);

    return (u16)r32(t, REG_MI_COM);
}

static void phy_write(struct tg3 *t, unsigned reg, u16 value)
{
    w32(t, REG_MI_COM, MI_COM_START | MI_COM_WRITE | PHY_ADDRESS << MI_COM_PHY_SHIFT | reg << MI_COM_REG_SHIFT | value);

    for(int i = 0; i < 5000 && (r32(t, REG_MI_COM) & MI_COM_START); i++) udelay(10);
}

/** Sets up the host interface with the interrupt masked and INTA down, as it stays until the card is opened. */
static void set_misc_host_ctrl(struct tg3 *t)
{
    pci_write_config_dword(t->pdev, PCI_MISC_HOST_CTRL, TG3_MHC_SETUP | TG3_MHC_CLEAR_INT | TG3_MHC_MASK_PCI_INT);
    pci_write_config_dword(t->pdev, PCI_MEM_WIN_BASE, 0);
}

/** Masks the interrupt at mailbox 0, read back so that the line is down before the handler returns. */
static void mask_interrupt(struct tg3 *t)
{
    w32(t, TG3_REG_INT_MAILBOX, 1);
    r32(t, TG3_REG_INT_MAILBOX);
}

/** Unmasks the interrupt, and polls again for a status block written while it was masked. */
static void unmask_interrupt(struct tg3 *t)
{
    w32(t, TG3_REG_INT_MAILBOX, 0);
    r32(t, TG3_REG_INT_MAILBOX);
    rmb();

    if(tg3_poll_again(le32_to_cpu(READ_ONCE(t->shared->status.status)))) napi_schedule(&t->napi);
}

/** Resets the core, with the bootcode's handshake: it answers FW_MAGIC with its complement once it is done. */
static void core_reset(struct tg3 *t)
{
    set_misc_host_ctrl(t);
    sram_write(t, SRAM_FW_MAILBOX, FW_MAGIC);
    w32(t, REG_GRC_MISC_CFG, GRC_MISC_CFG_CORE_RESET | GRC_MISC_CFG_PRESCALER);
    mdelay(1);

    // The reset clears the bus master bit and the swap settings.
    pci_set_master(t->pdev);
    set_misc_host_ctrl(t);

    for(int i = 0; i < 1000 && sram_read(t, SRAM_FW_MAILBOX) != ~(u32)FW_MAGIC; i++) udelay(100);

    w32(t, REG_GRC_MISC_CFG, GRC_MISC_CFG_PRESCALER);
}

static void check_link(struct tg3 *t)
{
    // BMSR latches a lost link: the second read is the state now.
    phy_read(t, MII_BMSR);

    bool up = phy_read(t, MII_BMSR) & BMSR_LSTATUS;

    if(up && !netif_carrier_ok(t->netdev))
        netif_carrier_on(t->netdev);
    else if(!up && netif_carrier_ok(t->netdev))
        netif_carrier_off(t->netdev);
}

static void set_rx_mode(struct tg3 *t)
{ w32(t, REG_RX_MODE, MODE_ENABLE | (t->netdev->flags & IFF_PROMISC ? RX_MODE_PROMISC : 0)); }

static void start_chip(struct tg3 *t)
{
    struct shared *s = t->shared;
    const u8      *a = t->netdev->dev_addr;

    core_reset(t);

    memset(&s->status, 0, sizeof(s->status));
    memset(s->tx, 0, sizeof(s->tx));
    memset(s->ret, 0, sizeof(s->ret));

    for(unsigned i = 0; i < RX_SLOTS; i++)
    {
        u64 address = dma_of(t, s->rx_buffers[i]);

        s->rx[i] = (struct rx_bd){.address_hi   = cpu_to_le32((u32)(address >> 32)),
                                  .address_lo   = cpu_to_le32((u32)address),
                                  .index_length = cpu_to_le32(i << 16 | BUFFER),
                                  .flags        = cpu_to_le32(BD_END),
                                  .opaque       = cpu_to_le32(i)};
    }

    t->tx_next = t->tx_clean = t->tx_busy = 0;
    t->rx_std_prod                        = RX_POSTED;
    t->ret_cons                           = 0;
    wmb();

    w32(t, REG_GRC_MODE, GRC_MODE_WSWAP_NONFRAME | GRC_MODE_WSWAP_DATA | GRC_MODE_BSWAP_DATA | GRC_MODE_HOST_SENDBDS);

    // The address, and every multicast group through the hash filter: the stack sorts them out.
    w32(t, REG_MAC_ADDR_HI, (u32)a[0] << 8 | a[1]);
    w32(t, REG_MAC_ADDR_LO, (u32)a[2] << 24 | (u32)a[3] << 16 | (u32)a[4] << 8 | a[5]);

    for(unsigned i = 0; i < 4; i++) w32(t, REG_HASH0 + 4 * i, ~0U);

    w32(t, REG_RX_MTU, ETH_FRAME_LEN + ETH_FCS_LEN + 4);

    // The standard receive ring in the receive BD initiator; the jumbo and mini rings off.
    u64 rx = dma_of(t, s->rx);

    w32(t, REG_RX_STD_RCB, (u32)(rx >> 32));
    w32(t, REG_RX_STD_RCB + 4, (u32)rx);
    w32(t, REG_RX_STD_RCB + 8, BUFFER << 16);
    w32(t, REG_RX_STD_RCB + 12, 0x6000);
    w32(t, REG_RX_JUMBO_RCB + 8, RCB_DISABLED);
    w32(t, REG_RX_MINI_RCB + 8, RCB_DISABLED);

    // The send ring and the return ring, in SRAM.
    u64 tx = dma_of(t, s->tx), ret = dma_of(t, s->ret);

    sram_write(t, SRAM_TX_RCB, (u32)(tx >> 32));
    sram_write(t, SRAM_TX_RCB + 4, (u32)tx);
    sram_write(t, SRAM_TX_RCB + 8, TX_SLOTS << 16);
    sram_write(t, SRAM_TX_RCB + 12, 0x4000);
    sram_write(t, SRAM_RX_RET_RCB, (u32)(ret >> 32));
    sram_write(t, SRAM_RX_RET_RCB + 4, (u32)ret);
    sram_write(t, SRAM_RX_RET_RCB + 8, RET_SLOTS << 16);
    sram_write(t, SRAM_RX_RET_RCB + 12, 0);

    // The status block after every frame, without statistics.
    u64 status = dma_of(t, &s->status);

    w32(t, REG_HOSTCC_RX_TICKS, 0);
    w32(t, REG_HOSTCC_TX_TICKS, 0);
    w32(t, REG_HOSTCC_RX_FRAMES, 1);
    w32(t, REG_HOSTCC_TX_FRAMES, 1);
    w32(t, REG_HOSTCC_STATS_TICKS, 0);
    w32(t, REG_HOSTCC_STATS_HI, 0);
    w32(t, REG_HOSTCC_STATS_LO, 0);
    w32(t, REG_HOSTCC_STATUS_HI, (u32)(status >> 32));
    w32(t, REG_HOSTCC_STATUS_LO, (u32)status);
    w32(t, REG_HOSTCC_MODE, MODE_ENABLE);

    for(unsigned i = 0; i < ARRAY_SIZE(blocks); i++) w32(t, blocks[i], MODE_ENABLE);

    w32(t, REG_MI_MODE, 0);
    w32(t, REG_MAC_MODE, MAC_MODE_PORT_GMII);
    w32(t, REG_TX_MODE, MODE_ENABLE);
    set_rx_mode(t);

    mask_interrupt(t);
    w32(t, REG_RX_RET_CONS, 0);
    w32(t, REG_RX_STD_PROD, t->rx_std_prod);
    phy_write(t, MII_BMCR, BMCR_ANENABLE | BMCR_ANRESTART);
}

static void reclaim_tx(struct tg3 *t)
{
    unsigned consumer = le16_to_cpu(READ_ONCE(t->shared->status.index[0].tx_consumer)) % TX_SLOTS;

    while(t->tx_busy && t->tx_clean != consumer)
    {
        t->netdev->stats.tx_packets++;
        t->netdev->stats.tx_bytes += le32_to_cpu(t->shared->tx[t->tx_clean].length_flags) >> 16;
        t->tx_clean = (t->tx_clean + 1) % TX_SLOTS;
        t->tx_busy--;
    }

    if(netif_queue_stopped(t->netdev) && t->tx_busy < TX_SLOTS - 1) netif_wake_queue(t->netdev);
}

static int tg3_poll(struct napi_struct *napi, int budget)
{
    struct tg3 *t    = container_of(napi, struct tg3, napi);
    int         done = 0;
    u32         flags;

    // Taken before the indices are read: an update after it sets it again.
    flags = le32_to_cpu(READ_ONCE(t->shared->status.status));
    WRITE_ONCE(t->shared->status.status, cpu_to_le32(flags & ~(TG3_SB_UPDATED | TG3_SB_LINK_CHANGED)));
    rmb();

    if(flags & TG3_SB_LINK_CHANGED) check_link(t);

    reclaim_tx(t);

    unsigned producer = le16_to_cpu(READ_ONCE(t->shared->status.index[0].rx_producer)) % RET_SLOTS;

    while(done < budget && t->ret_cons != producer)
    {
        struct rx_bd *d      = &t->shared->ret[t->ret_cons];
        u32           il     = le32_to_cpu(d->index_length);
        unsigned      slot   = (il >> 16) % RX_SLOTS;
        unsigned      length = il & 0xFFFF;  // With the checksum.

        rmb();

        if((le32_to_cpu(d->flags) & RXD_ERROR) || length < ETH_ZLEN + ETH_FCS_LEN || length > BUFFER)
            t->netdev->stats.rx_errors++;
        else
        {
            length -= ETH_FCS_LEN;

            struct sk_buff *skb = netdev_alloc_skb_ip_align(t->netdev, length);

            if(skb)
            {
                skb_put_data(skb, t->shared->rx_buffers[slot], length);
                skb->protocol = eth_type_trans(skb, t->netdev);
                t->netdev->stats.rx_packets++;
                t->netdev->stats.rx_bytes += length;
                napi_gro_receive(napi, skb);
            }
            else
                t->netdev->stats.rx_dropped++;
        }

        // The ring's descriptors keep their buffers: posting one more gives back the one just used.
        t->ret_cons    = (t->ret_cons + 1) % RET_SLOTS;
        t->rx_std_prod = (t->rx_std_prod + 1) % RX_SLOTS;
        done++;
    }

    if(done)
    {
        wmb();
        w32(t, REG_RX_RET_CONS, t->ret_cons);
        w32(t, REG_RX_STD_PROD, t->rx_std_prod);
    }

    if(done < budget)
    {
        napi_complete_done(napi, done);
        unmask_interrupt(t);
    }

    return done;
}

/**
 * On the card's interrupt, or each millisecond as the kernel polls it. INTA is level triggered and stays asserted
 * until mailbox 0 masks it, so the handler masks it whenever the card interrupts, and leaves the rest to the poll.
 */
static irqreturn_t tg3_interrupt(int irq, void *context)
{
    struct tg3 *t = context;
    (void)irq;

    if(!tg3_interrupt_is_ours(le32_to_cpu(READ_ONCE(t->shared->status.status)), r32(t, TG3_REG_PCI_STATE)))
        return IRQ_NONE;

    mask_interrupt(t);
    napi_schedule(&t->napi);
    return IRQ_HANDLED;
}

static netdev_tx_t tg3_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct tg3 *t = netdev_priv(netdev);

    reclaim_tx(t);

    if(skb->len > BUFFER)
    {
        netdev->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }

    if(t->tx_busy >= TX_SLOTS - 1)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    unsigned      slot    = t->tx_next;
    unsigned      length  = skb->len < ETH_ZLEN ? ETH_ZLEN : skb->len;
    u8           *buffer  = t->shared->tx_buffers[slot];
    struct tx_bd *d       = &t->shared->tx[slot];
    u64           address = dma_of(t, buffer);

    memcpy(buffer, skb->data, skb->len);

    if(length > skb->len) memset(buffer + skb->len, 0, length - skb->len);

    dev_consume_skb_any(skb);

    d->address_hi   = cpu_to_le32((u32)(address >> 32));
    d->address_lo   = cpu_to_le32((u32)address);
    d->length_flags = cpu_to_le32(length << 16 | BD_END);
    d->vlan         = 0;
    wmb();

    t->tx_next = (slot + 1) % TX_SLOTS;
    t->tx_busy++;
    w32(t, REG_TX_HOST_PROD, t->tx_next);

    if(t->tx_busy >= TX_SLOTS - 1) netif_stop_queue(netdev);

    return NETDEV_TX_OK;
}

static void tg3_set_rx_mode(struct net_device *netdev)
{
    struct tg3 *t = netdev_priv(netdev);

    if(netif_running(netdev)) set_rx_mode(t);
}

static int tg3_open(struct net_device *netdev)
{
    struct tg3 *t = netdev_priv(netdev);

    start_chip(t);
    napi_enable(&t->napi);
    netif_start_queue(netdev);
    check_link(t);

    // INTA allowed from now on, mailbox 0 masking and unmasking it.
    pci_write_config_dword(t->pdev, PCI_MISC_HOST_CTRL, TG3_MHC_SETUP);
    unmask_interrupt(t);
    return 0;
}

static int tg3_stop(struct net_device *netdev)
{
    struct tg3 *t = netdev_priv(netdev);

    mask_interrupt(t);
    pci_write_config_dword(t->pdev, PCI_MISC_HOST_CTRL, TG3_MHC_SETUP | TG3_MHC_MASK_PCI_INT);
    w32(t, REG_RX_MODE, 0);
    w32(t, REG_TX_MODE, 0);
    w32(t, REG_HOSTCC_MODE, 0);
    netif_stop_queue(netdev);
    napi_disable(&t->napi);
    netif_carrier_off(netdev);
    return 0;
}

static const struct net_device_ops tg3_ops = {
    .ndo_open        = tg3_open,
    .ndo_stop        = tg3_stop,
    .ndo_start_xmit  = tg3_xmit,
    .ndo_set_rx_mode = tg3_set_rx_mode,
};

/// TG3.SYS's own switch: /NOMSI keeps its cards off MSI, which the BCM5700 to BCM5704 have but do not get right.
static bool no_msi;

static const dos64_switch tg3_switches[] = {
    {"NOMSI", &no_msi},
    {   NULL,    NULL},
};

/// The cards' names, for the announcement (D135).
static const char *const card_names[] = {"Broadcom BCM5700", "Broadcom BCM5701", "Broadcom BCM5702", "Broadcom BCM5703",
                                         "Broadcom BCM5704"};

static int tg3_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    if(pci_enable_device(pdev)) return -ENODEV;

    pci_set_master(pdev);

    struct net_device *netdev = alloc_etherdev(sizeof(struct tg3));

    if(!netdev) return -ENOMEM;

    struct tg3 *t = netdev_priv(netdev);
    int         r = -ENODEV;
    u8          mac[ETH_ALEN];

    t->pdev   = pdev;
    t->netdev = netdev;
    SET_NETDEV_DEV(netdev, &pdev->dev);
    pci_set_drvdata(pdev, t);

    t->io = pci_iomap(pdev, 0, 0x10000);

    if(!t->io) goto fail;

    core_reset(t);

    // The bootcode's board data, marked "HK", else the address it loaded into MAC_ADDR_0.
    u32 hi = sram_read(t, SRAM_MAC_HI), lo = sram_read(t, SRAM_MAC_LO);

    if(hi >> 16 != MAC_SIGNATURE)
    {
        hi = r32(t, REG_MAC_ADDR_HI);
        lo = r32(t, REG_MAC_ADDR_LO);
    }

    mac[0] = (u8)(hi >> 8);
    mac[1] = (u8)hi;

    for(int i = 0; i < 4; i++) mac[2 + i] = (u8)(lo >> (24 - 8 * i));

    if(is_valid_ether_addr(mac))
        eth_hw_addr_set(netdev, mac);
    else
        eth_hw_addr_random(netdev);

    r         = -ENOMEM;
    t->shared = dma_alloc_coherent(&pdev->dev, sizeof(struct shared), &t->shared_dma, GFP_KERNEL);

    if(!t->shared) goto fail;

    // With /NOMSI the kernel is told to leave MSI off: the card's INTx line, or polling.
    if(no_msi) dos64k_pci_no_msi(pdev->index);

    if((r = request_irq(pdev->irq, tg3_interrupt, IRQF_SHARED, DRV_NAME, t)) < 0) goto fail;

    netdev->netdev_ops = &tg3_ops;
    netdev->dos64_card = card_names[id->driver_data];
    netif_napi_add(netdev, &t->napi, tg3_poll);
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

static void tg3_remove(struct pci_dev *pdev)
{
    struct tg3 *t = pci_get_drvdata(pdev);

    unregister_netdev(t->netdev);
    free_irq(pdev->irq, t);
    core_reset(t);
    dma_free_coherent(&pdev->dev, sizeof(struct shared), t->shared, t->shared_dma);
    free_netdev(t->netdev);
}

static const struct pci_device_id tg3_ids[] = {
    {PCI_DEVICE(0x14E4, 0x1644), .driver_data = 0}, // BCM5700
    {PCI_DEVICE(0x14E4, 0x1645), .driver_data = 1}, // BCM5701, LEMU's bcm5701
    {PCI_DEVICE(0x14E4, 0x1646), .driver_data = 2}, // BCM5702
    {PCI_DEVICE(0x14E4, 0x16A6), .driver_data = 2}, // BCM5702X
    {PCI_DEVICE(0x14E4, 0x16C6), .driver_data = 2}, // BCM5702A3
    {PCI_DEVICE(0x14E4, 0x1647), .driver_data = 3}, // BCM5703
    {PCI_DEVICE(0x14E4, 0x16A7), .driver_data = 3}, // BCM5703X
    {PCI_DEVICE(0x14E4, 0x16C7), .driver_data = 3}, // BCM5703A3
    {PCI_DEVICE(0x14E4, 0x1648), .driver_data = 4}, // BCM5704, LEMU's bcm5704
    {PCI_DEVICE(0x14E4, 0x1649), .driver_data = 4}, // BCM5704S
    {PCI_DEVICE(0x14E4, 0x16A8), .driver_data = 4}, // BCM5704S
    {0},
};

MODULE_DEVICE_TABLE(pci, tg3_ids);

static struct pci_driver tg3_driver = {
    .name     = DRV_NAME,
    .id_table = tg3_ids,
    .probe    = tg3_probe,
    .remove   = tg3_remove,
};

module_pci_driver(tg3_driver);