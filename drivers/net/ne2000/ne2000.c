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
 * @file ne2000.c
 * @brief NE2000.SYS: Novell's NE2000 and its clones, on PCI (the Realtek RTL8029 and others) and on ISA.
 *
 * Written from National Semiconductor's DP8390D datasheet and the NE2000's usual layout, on DOS64's Linux driver
 * interface (D128): Linux's ne2k-pci and ne are GPL-2.0-only, so they are not ported. The card's 16 KiB of memory,
 * from 4000h, holds one frame to send and the receive ring; frames go in and out of it by remote DMA through the data
 * port, 16 bits at a time with string instructions. One frame is sent at a time.
 *
 * PCI cards are found by their IDs. ISA cards have no IDs: the command line gives each one's ports and IRQ, as
 * `/IO:300 /IRQ:9`, and several pairs give several cards; without /IRQ: the card is polled every millisecond, and
 * without /IO: no ISA port is probed, since probing could upset other ISA hardware. /Q leaves out the announcement
 * of each card on the console (D135).
 */

#define DRV_NAME        "ne2000"
#define DOS64_LINK_NAME "NE2000"

#include <drvargs/drvargs.h>
#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/pci.h>

/// Registers: page 0's, then page 1's; the NE2000's data and reset ports.

#define REG_CR     0x00
#define REG_PSTART 0x01
#define REG_PSTOP  0x02
#define REG_BNRY   0x03
#define REG_TPSR   0x04
#define REG_TBCR0  0x05
#define REG_TBCR1  0x06
#define REG_ISR    0x07
#define REG_RSAR0  0x08
#define REG_RSAR1  0x09
#define REG_RBCR0  0x0A
#define REG_RBCR1  0x0B
#define REG_RCR    0x0C
#define REG_TCR    0x0D
#define REG_DCR    0x0E
#define REG_IMR    0x0F
#define REG_PAR0   0x01
#define REG_CURR   0x07
#define REG_MAR0   0x08
#define REG_DATA   0x10
#define REG_RESET  0x1F
#define PORTS      0x20

#define CR_STP      0x01
#define CR_STA      0x02
#define CR_TXP      0x04
#define CR_RD_READ  0x08
#define CR_RD_WRITE 0x10
#define CR_RD_ABORT 0x20
#define CR_PAGE0    0x00
#define CR_PAGE1    0x40

#define ISR_PRX    0x01
#define ISR_PTX    0x02
#define ISR_RXE    0x04
#define ISR_TXE    0x08
#define ISR_OVW    0x10
#define ISR_CNT    0x20
#define ISR_RDC    0x40
#define ISR_RST    0x80
#define INTERRUPTS (ISR_PRX | ISR_PTX | ISR_RXE | ISR_TXE | ISR_OVW | ISR_CNT)

#define DCR_WTS 0x01  ///< Word-wide DMA.
#define DCR_LS  0x08  ///< Normal operation, not loopback.
#define DCR_FT8 0x40  ///< FIFO threshold of 8 bytes.

#define RCR_AB  0x04
#define RCR_AM  0x08
#define RCR_PRO 0x10
#define RCR_MON 0x20

#define TCR_LOOPBACK 0x02

#define RSR_PRX 0x01

/// The card's memory, in 256-byte pages: a frame to send, then the receive ring.
#define TX_PAGE  0x40
#define RX_FIRST 0x46
#define RX_STOP  0x80

#define ISA_MAX 4

struct ne2000
{
    struct net_device *netdev;
    struct device     *dev;
    struct napi_struct napi;
    u16                port;
    struct pci_dev    *pdev;     ///< NULL for an ISA card.
    int                isa_irq;  ///< -1 when polled.
    int                poll_timer;
    u8                 next;  ///< The ring's page the next frame starts at.
    bool               tx_busy;
    unsigned           tx_length;
    u8                 rcr;
};

static u8 r8(struct ne2000 *n, unsigned reg) { return inb((u16)(n->port + reg)); }

static void w8(struct ne2000 *n, unsigned reg, u8 v) { outb(v, (u16)(n->port + reg)); }

/** Sets up a remote DMA of @p bytes at the card's @p address. */
static void remote_dma(struct ne2000 *n, u16 address, unsigned bytes, u8 command)
{
    w8(n, REG_CR, CR_PAGE0 | CR_RD_ABORT | CR_STA);
    w8(n, REG_ISR, ISR_RDC);
    w8(n, REG_RBCR0, (u8)bytes);
    w8(n, REG_RBCR1, (u8)(bytes >> 8));
    w8(n, REG_RSAR0, (u8)address);
    w8(n, REG_RSAR1, (u8)(address >> 8));
    w8(n, REG_CR, CR_PAGE0 | command | CR_STA);
}

/** Waits for a remote DMA's end. */
static void remote_dma_done(struct ne2000 *n)
{
    for(int i = 0; i < 10000 && !(r8(n, REG_ISR) & ISR_RDC); i++) udelay(1);

    w8(n, REG_ISR, ISR_RDC);
}

/** Reads @p bytes of the card's memory from @p address, 16 bits at a time, with one string instruction. */
static void card_read(struct ne2000 *n, u16 address, void *buffer, unsigned bytes)
{
    u8    *to    = buffer;
    size_t words = bytes / 2;
    u16    port  = (u16)(n->port + REG_DATA);

    remote_dma(n, address, (bytes + 1) & ~1U, CR_RD_READ);
    __asm__ volatile("rep insw" : "+D"(to), "+c"(words) : "d"(port) : "memory");

    if(bytes & 1) *to = (u8)inw(port);

    remote_dma_done(n);
}

/** Writes @p bytes (even) to the card's memory at @p address. */
static void card_write(struct ne2000 *n, u16 address, const void *buffer, unsigned bytes)
{
    const u8 *from  = buffer;
    size_t    words = bytes / 2;
    u16       port  = (u16)(n->port + REG_DATA);

    remote_dma(n, address, bytes, CR_RD_WRITE);
    __asm__ volatile("rep outsw" : "+S"(from), "+c"(words) : "d"(port) : "memory");
    remote_dma_done(n);
}

/** Resets the card: false when nothing answers at its ports. */
static bool reset(struct ne2000 *n)
{
    w8(n, REG_RESET, r8(n, REG_RESET));

    for(int i = 0; i < 1000; i++)
    {
        if(r8(n, REG_ISR) & ISR_RST)
        {
            w8(n, REG_ISR, 0xFF);
            return true;
        }

        udelay(10);
    }

    return false;
}

/** Stops the card and sets it up in loopback, its address and ring set: what both opening and recovery need. */
static void setup(struct ne2000 *n)
{
    w8(n, REG_CR, CR_PAGE0 | CR_RD_ABORT | CR_STP);
    w8(n, REG_DCR, DCR_FT8 | DCR_LS | DCR_WTS);
    w8(n, REG_RBCR0, 0);
    w8(n, REG_RBCR1, 0);
    w8(n, REG_RCR, RCR_MON);
    w8(n, REG_TCR, TCR_LOOPBACK);
    w8(n, REG_TPSR, TX_PAGE);
    w8(n, REG_PSTART, RX_FIRST);
    w8(n, REG_BNRY, RX_FIRST);
    w8(n, REG_PSTOP, RX_STOP);
    w8(n, REG_ISR, 0xFF);
    w8(n, REG_IMR, 0);

    unsigned long flags;

    local_irq_save(flags);
    w8(n, REG_CR, CR_PAGE1 | CR_RD_ABORT | CR_STP);

    for(unsigned i = 0; i < ETH_ALEN; i++) w8(n, REG_PAR0 + i, n->netdev->dev_addr[i]);

    // Every multicast group passes the hash filter: the stack sorts them out.
    for(unsigned i = 0; i < 8; i++) w8(n, REG_MAR0 + i, 0xFF);

    w8(n, REG_CURR, RX_FIRST + 1);
    w8(n, REG_CR, CR_PAGE0 | CR_RD_ABORT | CR_STP);
    local_irq_restore(flags);

    n->next    = RX_FIRST + 1;
    n->tx_busy = false;
}

/** Starts the card set up by setup(). */
static void start(struct ne2000 *n)
{
    w8(n, REG_CR, CR_PAGE0 | CR_RD_ABORT | CR_STA);
    w8(n, REG_TCR, 0);
    w8(n, REG_RCR, n->rcr);
    w8(n, REG_ISR, 0xFF);
    w8(n, REG_IMR, INTERRUPTS);
}

/** The ring's current page, where the card writes next. */
static u8 current_page(struct ne2000 *n)
{
    unsigned long flags;

    local_irq_save(flags);
    w8(n, REG_CR, CR_PAGE1 | CR_RD_ABORT | CR_STA);

    u8 page = r8(n, REG_CURR);

    w8(n, REG_CR, CR_PAGE0 | CR_RD_ABORT | CR_STA);
    local_irq_restore(flags);
    return page;
}

/** Recovers from a full ring, as the datasheet asks: stop, empty the ring, start again. */
static void recover_overflow(struct ne2000 *n)
{
    n->netdev->stats.rx_over_errors++;
    setup(n);
    start(n);

    if(n->tx_busy)
    {
        n->tx_busy = false;
        netif_wake_queue(n->netdev);
    }
}

static void reclaim_tx(struct ne2000 *n, u8 status)
{
    if(!n->tx_busy || !(status & (ISR_PTX | ISR_TXE))) return;

    if(status & ISR_TXE)
        n->netdev->stats.tx_errors++;
    else
    {
        n->netdev->stats.tx_packets++;
        n->netdev->stats.tx_bytes += n->tx_length;
    }

    n->tx_busy = false;
    netif_wake_queue(n->netdev);
}

static int ne2000_poll(struct napi_struct *napi, int budget)
{
    struct ne2000 *n      = container_of(napi, struct ne2000, napi);
    int            done   = 0;
    u8             status = r8(n, REG_ISR);

    w8(n, REG_ISR, status & (ISR_PRX | ISR_PTX | ISR_RXE | ISR_TXE | ISR_CNT));
    reclaim_tx(n, status);

    if(status & ISR_OVW)
    {
        recover_overflow(n);
        napi_complete_done(napi, 0);
        return 0;
    }

    while(done < budget && n->next != current_page(n))
    {
        u8 header[4];  // Receive status, next page, length low and high.

        card_read(n, (u16)(n->next << 8), header, sizeof(header));

        // The count includes the header, and the checksum where the card keeps it (QEMU's does not): the stack takes
        // a frame with 4 bytes too many, as IP and ARP carry their own lengths.
        unsigned length = header[2] | header[3] << 8;
        u8       next   = header[1];

        if(next < RX_FIRST || next >= RX_STOP || length < 4 + ETH_ZLEN || length > 4 + ETH_FRAME_LEN + ETH_FCS_LEN)
        {
            // A broken header: the ring cannot be followed, so it starts over.
            n->netdev->stats.rx_errors++;
            recover_overflow(n);
            break;
        }

        unsigned frame = length - 4;

        if(!(header[0] & RSR_PRX))
            n->netdev->stats.rx_errors++;
        else
        {
            struct sk_buff *skb = netdev_alloc_skb_ip_align(n->netdev, frame);

            if(skb)
            {
                u8      *to    = skb_put(skb, frame);
                u16      start = (u16)((n->next << 8) + 4);
                unsigned first = min(frame, (unsigned)(RX_STOP << 8) - start);

                // A frame that runs past the ring's end goes on from its start.
                card_read(n, start, to, first);

                if(first < frame) card_read(n, RX_FIRST << 8, to + first, frame - first);

                skb->protocol = eth_type_trans(skb, n->netdev);
                n->netdev->stats.rx_packets++;
                n->netdev->stats.rx_bytes += frame;
                napi_gro_receive(napi, skb);
            }
            else
                n->netdev->stats.rx_dropped++;
        }

        n->next = next;
        w8(n, REG_BNRY, next == RX_FIRST ? RX_STOP - 1 : next - 1);
        done++;
    }

    if(done < budget)
    {
        napi_complete_done(napi, done);
        w8(n, REG_IMR, INTERRUPTS);
    }

    return done;
}

/** The card's interrupt, or each millisecond when it is polled: only ISR and IMR are touched here. */
static void interrupt(struct ne2000 *n)
{
    u8 status = r8(n, REG_ISR);

    if(!(status & INTERRUPTS) || status == 0xFF) return;

    w8(n, REG_IMR, 0);
    napi_schedule(&n->napi);
}

static irqreturn_t ne2000_pci_interrupt(int irq, void *context)
{
    (void)irq;
    interrupt(context);
    return IRQ_HANDLED;
}

static void ne2000_isa_interrupt(void *context) { interrupt(context); }

static netdev_tx_t ne2000_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct ne2000 *n = netdev_priv(netdev);

    if(skb->len > ETH_FRAME_LEN)
    {
        netdev->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }

    if(n->tx_busy)
    {
        // A finished send whose interrupt has not been seen yet.
        u8 status = r8(n, REG_ISR);

        w8(n, REG_ISR, status & (ISR_PTX | ISR_TXE));
        reclaim_tx(n, status);
    }

    if(n->tx_busy)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    static u8 frame[ETH_FRAME_LEN + 1];
    unsigned  length = skb->len < ETH_ZLEN ? ETH_ZLEN : skb->len;

    memcpy(frame, skb->data, skb->len);

    if(length > skb->len) memset(frame + skb->len, 0, length - skb->len);

    dev_consume_skb_any(skb);
    frame[length] = 0;
    card_write(n, TX_PAGE << 8, frame, (length + 1) & ~1U);

    n->tx_length = length;
    n->tx_busy   = true;
    w8(n, REG_TPSR, TX_PAGE);
    w8(n, REG_TBCR0, (u8)length);
    w8(n, REG_TBCR1, (u8)(length >> 8));
    w8(n, REG_CR, CR_PAGE0 | CR_RD_ABORT | CR_TXP | CR_STA);
    return NETDEV_TX_OK;
}

static void ne2000_set_rx_mode(struct net_device *netdev)
{
    struct ne2000 *n = netdev_priv(netdev);

    n->rcr = RCR_AB | RCR_AM | (netdev->flags & IFF_PROMISC ? RCR_PRO : 0);

    if(netif_running(netdev)) w8(n, REG_RCR, n->rcr);
}

static int ne2000_open(struct net_device *netdev)
{
    struct ne2000 *n = netdev_priv(netdev);

    ne2000_set_rx_mode(netdev);
    setup(n);
    napi_enable(&n->napi);
    netif_start_queue(netdev);
    start(n);
    netif_carrier_on(netdev);  // The DP8390 does not know of the link.
    return 0;
}

static int ne2000_stop(struct net_device *netdev)
{
    struct ne2000 *n = netdev_priv(netdev);

    w8(n, REG_IMR, 0);
    w8(n, REG_CR, CR_PAGE0 | CR_RD_ABORT | CR_STP);
    netif_stop_queue(netdev);
    napi_disable(&n->napi);
    netif_carrier_off(netdev);
    return 0;
}

static const struct net_device_ops ne2000_ops = {
    .ndo_open        = ne2000_open,
    .ndo_stop        = ne2000_stop,
    .ndo_start_xmit  = ne2000_xmit,
    .ndo_set_rx_mode = ne2000_set_rx_mode,
};

/**
 * Finds a card at @p port, resets it and reads its address from its PROM, which holds each byte twice in word mode;
 * the NE2000 marks its PROM with 'W' (57h) at bytes 14 and 15. Returns the new device, or NULL.
 */
static struct ne2000 *create(u16 port, struct device *dev, const char *where)
{
    struct net_device *netdev = alloc_etherdev(sizeof(struct ne2000));

    if(!netdev) return NULL;

    struct ne2000 *n = netdev_priv(netdev);
    u8             prom[32];
    u8             mac[ETH_ALEN];

    n->netdev     = netdev;
    n->dev        = dev;
    n->port       = port;
    n->isa_irq    = -1;
    n->poll_timer = -1;
    SET_NETDEV_DEV(netdev, dev);

    if(!reset(n))
    {
        dev_err(dev, "no NE2000 answers at %s", where);
        free_netdev(netdev);
        return NULL;
    }

    w8(n, REG_CR, CR_PAGE0 | CR_RD_ABORT | CR_STP);
    w8(n, REG_DCR, DCR_FT8 | DCR_LS | DCR_WTS);
    w8(n, REG_RBCR0, 0);
    w8(n, REG_RBCR1, 0);
    w8(n, REG_IMR, 0);
    w8(n, REG_ISR, 0xFF);
    w8(n, REG_RCR, RCR_MON);
    w8(n, REG_TCR, TCR_LOOPBACK);
    card_read(n, 0, prom, sizeof(prom));

    if(prom[28] != 0x57 || prom[30] != 0x57) dev_warn(dev, "no NE2000 signature in the PROM at %s", where);

    for(int i = 0; i < ETH_ALEN; i++) mac[i] = prom[2 * i];

    if(is_valid_ether_addr(mac))
        eth_hw_addr_set(netdev, mac);
    else
        eth_hw_addr_random(netdev);

    netdev->netdev_ops = &ne2000_ops;
    netif_napi_add(netdev, &n->napi, ne2000_poll);
    netif_carrier_off(netdev);
    return n;
}

/// The cards' names, for the announcement (D135).
static const char *const card_names[] = {
    "Realtek RTL8029", "Winbond 89C940", "Winbond W89C940F", "Compex RL2000",  "KTI ET32P2",
    "NetVin NV5000SC", "VIA 86C926",     "SureCom NE34",     "Holtek HT80232", "Holtek HT80229",
};

/// PCI cards.

static int ne2000_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    if(pci_enable_device(pdev) || !(pci_resource_flags(pdev, 0) & IORESOURCE_IO)) return -ENODEV;

    pci_set_master(pdev);

    struct ne2000 *n = create((u16)pci_resource_start(pdev, 0), &pdev->dev, pdev->dev.name);

    if(!n) return -ENODEV;

    n->pdev               = pdev;
    n->netdev->dos64_card = card_names[id->driver_data];
    pci_set_drvdata(pdev, n);

    int r = request_irq(pdev->irq, ne2000_pci_interrupt, IRQF_SHARED, DRV_NAME, n);

    if(r < 0)
    {
        free_netdev(n->netdev);
        return r;
    }

    if((r = register_netdev(n->netdev)) < 0)
    {
        free_irq(pdev->irq, n);
        free_netdev(n->netdev);
        return r;
    }

    dev_info(&pdev->dev, "NE2000 %04x:%04x card %s", pdev->vendor, pdev->device, n->netdev->name);
    return 0;
}

static void ne2000_remove(struct pci_dev *pdev)
{
    struct ne2000 *n = pci_get_drvdata(pdev);

    unregister_netdev(n->netdev);
    free_irq(pdev->irq, n);
    reset(n);
    free_netdev(n->netdev);
}

static const struct pci_device_id ne2000_ids[] = {
    {PCI_DEVICE(0x10EC, 0x8029), .driver_data = 0}, // Realtek RTL8029, and QEMU's ne2k_pci
    {PCI_DEVICE(0x1050, 0x0940), .driver_data = 1}, // Winbond 89C940
    {PCI_DEVICE(0x1050, 0x5A5A), .driver_data = 2}, // Winbond W89C940F
    {PCI_DEVICE(0x11F6, 0x1401), .driver_data = 3}, // Compex RL2000
    {PCI_DEVICE(0x8E2E, 0x3000), .driver_data = 4}, // KTI ET32P2
    {PCI_DEVICE(0x4A14, 0x5000), .driver_data = 5}, // NetVin NV5000SC
    {PCI_DEVICE(0x1106, 0x0926), .driver_data = 6}, // VIA 86C926
    {PCI_DEVICE(0x10BD, 0x0E34), .driver_data = 7}, // SureCom NE34
    {PCI_DEVICE(0x12C3, 0x0058), .driver_data = 8}, // Holtek HT80232
    {PCI_DEVICE(0x12C3, 0x5598), .driver_data = 9}, // Holtek HT80229
    {0},
};

MODULE_DEVICE_TABLE(pci, ne2000_ids);

static struct pci_driver ne2000_driver = {
    .name     = DRV_NAME,
    .id_table = ne2000_ids,
    .probe    = ne2000_probe,
    .remove   = ne2000_remove,
};

/// ISA cards, from the command line.

static struct device isa_devices[ISA_MAX];
static char          isa_names[ISA_MAX][16];

static void poll_isa(void *context) { interrupt(context); }

/** Adds the ISA card at @p port, on @p irq or polled when it is negative: true when it is there. */
static bool add_isa(unsigned slot, u16 port, int irq)
{
    char *name = isa_names[slot];

    // "isa:300h", without the C library's formatting.
    const char hex[] = "0123456789abcdef";
    unsigned   p     = 0;

    for(const char *s = "isa:"; *s; s++) name[p++] = *s;

    for(int shift = 8; shift >= 0; shift -= 4) name[p++] = hex[(port >> shift) & 15];

    name[p++] = 'h';
    name[p]   = 0;

    isa_devices[slot].name      = name;
    isa_devices[slot].isa_port  = port;
    isa_devices[slot].isa_ports = PORTS;
    isa_devices[slot].isa_irq   = (s8)irq;

    struct ne2000 *n = create(port, &isa_devices[slot], name);

    if(!n) return false;

    n->netdev->dos64_card = "NE2000";

    int r;

    if(irq >= 0)
    {
        if((r = dos64k_isa_interrupt((uint32_t)irq, ne2000_isa_interrupt, n)) < 0)
        {
            dev_err(&isa_devices[slot], "IRQ %d is not free (error %d)", irq, -r);
            free_netdev(n->netdev);
            return false;
        }

        n->isa_irq = irq;
    }
    else if((n->poll_timer = dos64k_timer_add(1, poll_isa, n)) < 0)
    {
        free_netdev(n->netdev);
        return false;
    }

    if(register_netdev(n->netdev) < 0)
    {
        if(n->isa_irq >= 0) dos64k_isa_interrupt_free((uint32_t)n->isa_irq);

        if(n->poll_timer >= 0) dos64k_timer_remove(n->poll_timer);

        free_netdev(n->netdev);
        return false;
    }

    if(irq >= 0)
        dev_info(&isa_devices[slot], "NE2000 card %s on IRQ %d", n->netdev->name, irq);
    else
        dev_info(&isa_devices[slot], "NE2000 card %s, polled", n->netdev->name);

    return true;
}

/** Reads a number in @p base after a switch's colon or equals sign: false when there is none, or more. */
static bool number(const char **text, unsigned base, unsigned *value)
{
    const char *s      = *text;
    unsigned    v      = 0;
    int         digits = 0;

    if(*s == ':' || *s == '=') s++;

    for(;; s++, digits++)
    {
        unsigned d;

        if(*s >= '0' && *s <= '9')
            d = (unsigned)(*s - '0');
        else if(base == 16 && (*s | 0x20) >= 'a' && (*s | 0x20) <= 'f')
            d = (unsigned)((*s | 0x20) - 'a' + 10);
        else
            break;

        v = v * base + d;
    }

    if(base == 16 && (*s | 0x20) == 'h') s++;

    *text  = s;
    *value = v;

    // The number is the whole of the switch's value, and fits.
    return digits > 0 && digits <= 8 && drvargs_word_end(*s);
}

static bool switch_is(const char **text, const char *name)
{
    const char *s = *text;

    for(; *name; name++, s++)
        if((*s & ~0x20) != *name) return false;

    *text = s;
    return true;
}

const char dos64_link_name[] = DOS64_LINK_NAME;

/**
 * Finds the PCI cards, then the ISA ones the command line names: `/IO:port` (hexadecimal) starts a card, and an
 * `/IRQ:n` after it gives its IRQ.
 */
int DriverEntry(const dos64_driver_info *info)
{
    // ABI 5 brought ISA interrupts and lines on the console, which ISA cards need.
    if(info->abi < 5)
    {
        dos64k_print("NE2000.SYS: needs a DOS64 kernel of driver ABI 5 or later; this one is of ABI %u", info->abi);
        return -DOS64_E_NOT_SUPPORTED;
    }

    // The switches are read before any card is taken, so that /Q holds for PCI cards too, and a wrong switch leaves no
    // card behind.
    int         cards = 0;
    unsigned    count = 0;
    u16         ports[ISA_MAX];
    int         irqs[ISA_MAX];
    const char *s = info->arguments ? info->arguments : "";

    while(*s)
    {
        unsigned value;

        if(*s == ' ' || *s == '\t')
        {
            s++;
            continue;
        }

        // A word that is no switch is refused, as is a switch it does not take or a wrong value, the driver saying
        // nothing on the console (D279).
        if(*s != '/' && *s != '-')
        {
            dos64k_log("ne2000: %s is no switch", s);
            return -DOS64_E_INVALID_PARAMETER;
        }

        s++;

        if(drvargs_is(s, "Q"))
        {
            dos64_quiet = true;
            s++;
        }
        else if(switch_is(&s, "IRQ"))
        {
            if(!number(&s, 10, &value) || value > 15 || count == 0)
            {
                dos64k_log("ne2000: /IRQ: needs a number from 0 to 15, after an /IO:");
                return -DOS64_E_INVALID_PARAMETER;
            }

            irqs[count - 1] = (int)value;
        }
        else if(switch_is(&s, "IO"))
        {
            if(!number(&s, 16, &value) || value < 0x100 || value > 0x3E0 || count == ISA_MAX)
            {
                dos64k_log("ne2000: /IO: needs a port from 100 to 3E0, at most %d cards", ISA_MAX);
                return -DOS64_E_INVALID_PARAMETER;
            }

            ports[count]  = (u16)value;
            irqs[count++] = -1;
        }
        else
        {
            dos64k_log("ne2000: unknown switch /%s; use /IO:port, /IRQ:n and /Q", s);
            return -DOS64_E_INVALID_PARAMETER;
        }
    }

    if((cards = pci_register_driver(&ne2000_driver)) < 0) cards = 0;

    for(unsigned i = 0; i < count; i++)
        if(add_isa(i, ports[i], irqs[i])) cards++;

    if(cards <= 0) dos64k_log("ne2000: no card found");

    return cards > 0 ? 0 : -DOS64_E_FILE_NOT_FOUND;
}