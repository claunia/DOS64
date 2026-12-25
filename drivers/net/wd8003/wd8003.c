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
 * @file wd8003.c
 * @brief WD8003.SYS: Western Digital's (later SMC's) WD8003E ISA Ethernet card, a DP8390 with shared memory.
 *
 * Written from National Semiconductor's DP8390D datasheet and the WD8003E's documented layout, on DOS64's Linux driver
 * interface (D128). The card's registers are at its base port: register 0 written is the memory select register
 * (bit 7 resets the card, bit 6 turns its memory on, bits 0-5 are address bits A13-A18 with A19 always set), bytes
 * 8-15 are the station address PROM, and the DP8390 is at base+10h. The card's 8 KiB of memory, which holds one frame
 * to send and the receive ring, sits in the ISA memory hole and is read and written directly.
 *
 * ISA cards come from the command line (D135): `/IO:port` (hexadecimal) starts a card, and `/IRQ:n` and
 * `/MEM:address` after it give its IRQ and memory, the address as a segment (D000) or a physical address (D0000);
 * without /MEM: the card is at D0000, without /IRQ: it is polled. /Q leaves out the announcement.
 */

#define DRV_NAME        "wd8003"
#define DOS64_LINK_NAME "WD8003"

#include <drvargs/drvargs.h>
#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>

/// The board's registers, then the DP8390's at NIC: page 0's, then page 1's.
#define REG_MSR  0x00
#define REG_PROM 0x08
#define NIC      0x10
#define PORTS    0x20

#define MSR_RESET 0x80
#define MSR_MENB  0x40

#define REG_CR     (NIC + 0x00)
#define REG_PSTART (NIC + 0x01)
#define REG_PSTOP  (NIC + 0x02)
#define REG_BNRY   (NIC + 0x03)
#define REG_TPSR   (NIC + 0x04)
#define REG_TBCR0  (NIC + 0x05)
#define REG_TBCR1  (NIC + 0x06)
#define REG_ISR    (NIC + 0x07)
#define REG_RBCR0  (NIC + 0x0A)
#define REG_RBCR1  (NIC + 0x0B)
#define REG_RCR    (NIC + 0x0C)
#define REG_TCR    (NIC + 0x0D)
#define REG_DCR    (NIC + 0x0E)
#define REG_IMR    (NIC + 0x0F)
#define REG_PAR0   (NIC + 0x01)
#define REG_CURR   (NIC + 0x07)
#define REG_MAR0   (NIC + 0x08)

#define CR_STP      0x01
#define CR_STA      0x02
#define CR_TXP      0x04
#define CR_RD_ABORT 0x20
#define CR_PAGE0    0x00
#define CR_PAGE1    0x40

#define ISR_PRX    0x01
#define ISR_PTX    0x02
#define ISR_RXE    0x04
#define ISR_TXE    0x08
#define ISR_OVW    0x10
#define ISR_CNT    0x20
#define ISR_RST    0x80
#define INTERRUPTS (ISR_PRX | ISR_PTX | ISR_RXE | ISR_TXE | ISR_OVW | ISR_CNT)

#define DCR_LS  0x08  ///< Normal operation; byte-wide, as the 8-bit card is.
#define DCR_FT8 0x40

#define RCR_AB  0x04
#define RCR_AM  0x08
#define RCR_PRO 0x10
#define RCR_MON 0x20

#define TCR_LOOPBACK 0x02

#define RSR_PRX 0x01

/// The card's memory, in 256-byte pages: a frame to send, then the receive ring.
#define MEMORY   0x2000
#define TX_PAGE  0x00
#define RX_FIRST 0x06
#define RX_STOP  0x20

#define CARDS_MAX 4

struct wd8003
{
    struct net_device *netdev;
    struct device      dev;
    char               name[16];
    struct napi_struct napi;
    u16                port;
    u32                memory_address;
    u8 __iomem        *memory;
    u8                 msr;
    int                irq;  ///< -1 when polled.
    int                poll_timer;
    u8                 next;
    bool               tx_busy;
    unsigned           tx_length;
    u8                 rcr;
};

static u8 r8(struct wd8003 *w, unsigned reg) { return inb((u16)(w->port + reg)); }

static void w8(struct wd8003 *w, unsigned reg, u8 v) { outb(v, (u16)(w->port + reg)); }

/** Resets the board and turns its memory on at its address. */
static void reset(struct wd8003 *w)
{
    w8(w, REG_MSR, MSR_RESET);
    udelay(100);
    w8(w, REG_MSR, w->msr);
    w8(w, REG_CR, CR_PAGE0 | CR_RD_ABORT | CR_STP);

    for(int i = 0; i < 1000 && !(r8(w, REG_ISR) & ISR_RST); i++) udelay(10);
}

/** Stops the NIC and sets it up in loopback, with its address and ring. */
static void setup(struct wd8003 *w)
{
    w8(w, REG_CR, CR_PAGE0 | CR_RD_ABORT | CR_STP);
    w8(w, REG_DCR, DCR_FT8 | DCR_LS);
    w8(w, REG_RBCR0, 0);
    w8(w, REG_RBCR1, 0);
    w8(w, REG_RCR, RCR_MON);
    w8(w, REG_TCR, TCR_LOOPBACK);
    w8(w, REG_TPSR, TX_PAGE);
    w8(w, REG_PSTART, RX_FIRST);
    w8(w, REG_BNRY, RX_FIRST);
    w8(w, REG_PSTOP, RX_STOP);
    w8(w, REG_ISR, 0xFF);
    w8(w, REG_IMR, 0);

    unsigned long flags;

    local_irq_save(flags);
    w8(w, REG_CR, CR_PAGE1 | CR_RD_ABORT | CR_STP);

    for(unsigned i = 0; i < ETH_ALEN; i++) w8(w, REG_PAR0 + i, w->netdev->dev_addr[i]);

    // Every multicast group passes the hash filter: the stack sorts them out.
    for(unsigned i = 0; i < 8; i++) w8(w, REG_MAR0 + i, 0xFF);

    w8(w, REG_CURR, RX_FIRST + 1);
    w8(w, REG_CR, CR_PAGE0 | CR_RD_ABORT | CR_STP);
    local_irq_restore(flags);

    w->next    = RX_FIRST + 1;
    w->tx_busy = false;
}

static void start(struct wd8003 *w)
{
    w8(w, REG_CR, CR_PAGE0 | CR_RD_ABORT | CR_STA);
    w8(w, REG_TCR, 0);
    w8(w, REG_RCR, w->rcr);
    w8(w, REG_ISR, 0xFF);
    w8(w, REG_IMR, INTERRUPTS);
}

static u8 current_page(struct wd8003 *w)
{
    unsigned long flags;

    local_irq_save(flags);
    w8(w, REG_CR, CR_PAGE1 | CR_RD_ABORT | CR_STA);

    u8 page = r8(w, REG_CURR);

    w8(w, REG_CR, CR_PAGE0 | CR_RD_ABORT | CR_STA);
    local_irq_restore(flags);
    return page;
}

static void recover(struct wd8003 *w)
{
    w->netdev->stats.rx_over_errors++;
    setup(w);
    start(w);

    if(w->tx_busy)
    {
        w->tx_busy = false;
        netif_wake_queue(w->netdev);
    }
}

static void reclaim_tx(struct wd8003 *w, u8 status)
{
    if(!w->tx_busy || !(status & (ISR_PTX | ISR_TXE))) return;

    if(status & ISR_TXE)
        w->netdev->stats.tx_errors++;
    else
    {
        w->netdev->stats.tx_packets++;
        w->netdev->stats.tx_bytes += w->tx_length;
    }

    w->tx_busy = false;
    netif_wake_queue(w->netdev);
}

static int wd8003_poll(struct napi_struct *napi, int budget)
{
    struct wd8003 *w      = container_of(napi, struct wd8003, napi);
    int            done   = 0;
    u8             status = r8(w, REG_ISR);

    w8(w, REG_ISR, status & (ISR_PRX | ISR_PTX | ISR_RXE | ISR_TXE | ISR_CNT));
    reclaim_tx(w, status);

    if(status & ISR_OVW)
    {
        recover(w);
        napi_complete_done(napi, 0);
        return 0;
    }

    while(done < budget && w->next != current_page(w))
    {
        const u8 __iomem *header = w->memory + (w->next << 8);
        u8                rsr    = readb(header);
        u8                next   = readb(header + 1);
        // The count includes the header, and the checksum where the card keeps it: the stack takes a frame with 4 bytes
        // too many, as IP and ARP carry their own lengths, as NE2000.SYS does (D135).
        unsigned          length = readb(header + 2) | readb(header + 3) << 8;

        if(next < RX_FIRST || next >= RX_STOP || length < 4 + ETH_ZLEN || length > 4 + ETH_FRAME_LEN + ETH_FCS_LEN)
        {
            w->netdev->stats.rx_errors++;
            recover(w);
            break;
        }

        unsigned frame = length - 4;

        if(!(rsr & RSR_PRX))
            w->netdev->stats.rx_errors++;
        else
        {
            struct sk_buff *skb = netdev_alloc_skb_ip_align(w->netdev, frame);

            if(skb)
            {
                u8      *to    = skb_put(skb, frame);
                unsigned start = (w->next << 8) + 4;
                unsigned first = min(frame, (unsigned)(RX_STOP << 8) - start);

                // A frame that runs past the ring's end goes on from its start.
                memcpy_fromio(to, w->memory + start, first);

                if(first < frame) memcpy_fromio(to + first, w->memory + (RX_FIRST << 8), frame - first);

                skb->protocol = eth_type_trans(skb, w->netdev);
                w->netdev->stats.rx_packets++;
                w->netdev->stats.rx_bytes += frame;
                napi_gro_receive(napi, skb);
            }
            else
                w->netdev->stats.rx_dropped++;
        }

        w->next = next;
        w8(w, REG_BNRY, next == RX_FIRST ? RX_STOP - 1 : next - 1);
        done++;
    }

    if(done < budget)
    {
        napi_complete_done(napi, done);
        w8(w, REG_IMR, INTERRUPTS);
    }

    return done;
}

/** The card's interrupt, or each millisecond when it is polled: only ISR and IMR are touched here. */
static void interrupt(void *context)
{
    struct wd8003 *w      = context;
    u8             status = r8(w, REG_ISR);

    if(!(status & INTERRUPTS) || status == 0xFF) return;

    w8(w, REG_IMR, 0);
    napi_schedule(&w->napi);
}

static netdev_tx_t wd8003_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct wd8003 *w = netdev_priv(netdev);

    if(skb->len > ETH_FRAME_LEN)
    {
        netdev->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }

    if(w->tx_busy)
    {
        u8 status = r8(w, REG_ISR);

        w8(w, REG_ISR, status & (ISR_PTX | ISR_TXE));
        reclaim_tx(w, status);
    }

    if(w->tx_busy)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    unsigned length = skb->len < ETH_ZLEN ? ETH_ZLEN : skb->len;

    memcpy_toio(w->memory + (TX_PAGE << 8), skb->data, skb->len);

    if(length > skb->len) memset_io(w->memory + (TX_PAGE << 8) + skb->len, 0, length - skb->len);

    dev_consume_skb_any(skb);

    w->tx_length = length;
    w->tx_busy   = true;
    w8(w, REG_TPSR, TX_PAGE);
    w8(w, REG_TBCR0, (u8)length);
    w8(w, REG_TBCR1, (u8)(length >> 8));
    w8(w, REG_CR, CR_PAGE0 | CR_RD_ABORT | CR_TXP | CR_STA);
    return NETDEV_TX_OK;
}

static void wd8003_set_rx_mode(struct net_device *netdev)
{
    struct wd8003 *w = netdev_priv(netdev);

    w->rcr = RCR_AB | RCR_AM | (netdev->flags & IFF_PROMISC ? RCR_PRO : 0);

    if(netif_running(netdev)) w8(w, REG_RCR, w->rcr);
}

static int wd8003_open(struct net_device *netdev)
{
    struct wd8003 *w = netdev_priv(netdev);

    wd8003_set_rx_mode(netdev);
    setup(w);
    napi_enable(&w->napi);
    netif_start_queue(netdev);
    start(w);
    netif_carrier_on(netdev);  // The DP8390 does not know of the link.
    return 0;
}

static int wd8003_stop(struct net_device *netdev)
{
    struct wd8003 *w = netdev_priv(netdev);

    w8(w, REG_IMR, 0);
    w8(w, REG_CR, CR_PAGE0 | CR_RD_ABORT | CR_STP);
    netif_stop_queue(netdev);
    napi_disable(&w->napi);
    netif_carrier_off(netdev);
    return 0;
}

static const struct net_device_ops wd8003_ops = {
    .ndo_open        = wd8003_open,
    .ndo_stop        = wd8003_stop,
    .ndo_start_xmit  = wd8003_xmit,
    .ndo_set_rx_mode = wd8003_set_rx_mode,
};

static void poll_card(void *context) { interrupt(context); }

/** Adds the card at @p port, its memory at @p memory, on @p irq or polled: true when it is there. */
static bool add_card(u16 port, u32 memory, int irq)
{
    struct net_device *netdev = alloc_etherdev(sizeof(struct wd8003));

    if(!netdev) return false;

    struct wd8003 *w = netdev_priv(netdev);
    u8             prom[8];
    u8             sum = 0;

    w->netdev         = netdev;
    w->port           = port;
    w->memory_address = memory;
    w->msr            = MSR_MENB | (u8)((memory >> 13) & 0x3F);
    w->irq            = irq;
    w->poll_timer     = -1;

    dos64k_format(w->name, sizeof(w->name), "isa:%03xh", port);
    w->dev.name      = w->name;
    w->dev.isa_port  = port;
    w->dev.isa_ports = PORTS;
    w->dev.isa_irq   = (s8)irq;
    SET_NETDEV_DEV(netdev, &w->dev);

    // The PROM: the address, the board's ID, and a checksum that makes the eight bytes add up to FFh.
    for(unsigned i = 0; i < 8; i++) sum = (u8)(sum + (prom[i] = r8(w, REG_PROM + i)));

    if(sum != 0xFF)
    {
        dev_err(&w->dev, "no WD8003 answers at %03xh (PROM checksum %02x)", port, sum);
        free_netdev(netdev);
        return false;
    }

    w->memory = ioremap(memory, MEMORY);

    if(!w->memory)
    {
        free_netdev(netdev);
        return false;
    }

    reset(w);

    if(is_valid_ether_addr(prom))
        eth_hw_addr_set(netdev, prom);
    else
        eth_hw_addr_random(netdev);

    netdev->netdev_ops = &wd8003_ops;
    netdev->dos64_card = prom[6] == 0x03 ? "Western Digital WD8003E" : "Western Digital WD80x3";
    netif_napi_add(netdev, &w->napi, wd8003_poll);
    netif_carrier_off(netdev);

    int r;

    if(irq >= 0)
    {
        if((r = dos64k_isa_interrupt((uint32_t)irq, interrupt, w)) < 0)
        {
            dev_err(&w->dev, "IRQ %d is not free (error %d)", irq, -r);
            free_netdev(netdev);
            return false;
        }
    }
    else if((w->poll_timer = dos64k_timer_add(1, poll_card, w)) < 0)
    {
        free_netdev(netdev);
        return false;
    }

    if(register_netdev(netdev) < 0)
    {
        if(irq >= 0) dos64k_isa_interrupt_free((uint32_t)irq);

        if(w->poll_timer >= 0) dos64k_timer_remove(w->poll_timer);

        free_netdev(netdev);
        return false;
    }

    // The announcement names the ports and IRQ; the memory goes beside it.
    if(!dos64_quiet) dos64k_print("    memory %05Xh-%05Xh", memory, memory + MEMORY - 1);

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

int DriverEntry(const dos64_driver_info *info)
{
    // ABI 5 brought ISA interrupts and lines on the console, which ISA cards need.
    if(info->abi < 5)
    {
        dos64k_print("WD8003.SYS: needs a DOS64 kernel of driver ABI 5 or later; this one is of ABI %u", info->abi);
        return -DOS64_E_NOT_SUPPORTED;
    }

    unsigned    count = 0, cards = 0;
    u16         ports[CARDS_MAX];
    u32         memories[CARDS_MAX];
    int         irqs[CARDS_MAX];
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
            dos64k_log("wd8003: %s is no switch", s);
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
                dos64k_log("wd8003: /IRQ: needs a number from 0 to 15, after an /IO:");
                return -DOS64_E_INVALID_PARAMETER;
            }

            irqs[count - 1] = (int)value;
        }
        else if(switch_is(&s, "MEM"))
        {
            if(!number(&s, 16, &value) || count == 0)
            {
                dos64k_log("wd8003: /MEM: needs an address, after an /IO:");
                return -DOS64_E_INVALID_PARAMETER;
            }

            // A segment, as DOS drivers take it, or a physical address.
            u32 address = value <= 0xFFFF ? value << 4 : value;

            if(address < 0x80000 || address > 0xFE000 || address & (MEMORY - 1))
            {
                dos64k_log("wd8003: /MEM: needs an 8 KiB boundary from 80000 to FE000");
                return -DOS64_E_INVALID_PARAMETER;
            }

            memories[count - 1] = address;
        }
        else if(switch_is(&s, "IO"))
        {
            if(!number(&s, 16, &value) || value < 0x100 || value > 0x3E0 || count == CARDS_MAX)
            {
                dos64k_log("wd8003: /IO: needs a port from 100 to 3E0, at most %d cards", CARDS_MAX);
                return -DOS64_E_INVALID_PARAMETER;
            }

            ports[count]    = (u16)value;
            memories[count] = 0xD0000;
            irqs[count++]   = -1;
        }
        else
        {
            dos64k_log("wd8003: unknown switch /%s; use /IO:port, /IRQ:n, /MEM:address and /Q", s);
            return -DOS64_E_INVALID_PARAMETER;
        }
    }

    if(!count) dos64k_log("wd8003: no card given: use /IO:port, and /IRQ:n and /MEM:address after it");

    for(unsigned i = 0; i < count; i++)
        if(add_card(ports[i], memories[i], irqs[i])) cards++;

    if(!cards) dos64k_log("wd8003: no card found");

    return cards ? 0 : -DOS64_E_FILE_NOT_FOUND;
}