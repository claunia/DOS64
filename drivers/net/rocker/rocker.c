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
 * @file rocker.c
 * @brief ROCKER.SYS: QEMU's rocker, an emulated switch whose front-panel ports each become an interface.
 *
 * Written from the Rocker Network Switch Register Programming Guide (QEMU's docs/specs/rocker.rst), on DOS64's Linux
 * driver interface (D128): Linux's rocker driver is not ported. The switch is driven through descriptor rings whose
 * buffers hold TLVs: a command ring, an event ring, and a transmit and a receive ring for each port. Its ports run in
 * OF-DPA mode, where nothing reaches the CPU until flows say so: opening a port adds an L2 interface group that
 * outputs to the CPU (port 0) with the VLAN popped, a VLAN flow that tags the port's untagged frames with a VLAN of
 * its own, and an ACL flow that sends everything on that VLAN to the group. Frames are copied in and out of
 * 1536-byte buffers. The switch interrupts only through MSI-X, a vector for each ring; the driver polls its rings each
 * millisecond instead.
 *
 * QEMU 11.0's and 11.1's OF-DPA code moves every frame it sends to the CPU one byte early and drops its last byte
 * (rocker_of_dpa.c steps over the EtherType with h_proto + 1 of a void pointer): the driver needs a QEMU without that
 * fault, as LEMU's, where DHCP and PING work through a port.
 */

#define DRV_NAME        "rocker"
#define DOS64_LINK_NAME "ROCKER"

#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/pci.h>
#include <linux/timer.h>

/// Registers.
#define REG_CONTROL          0x0300
#define REG_PORT_PHYS_COUNT  0x0304
#define REG_PORT_PHYS_LINK   0x0310
#define REG_PORT_PHYS_ENABLE 0x0318
#define REG_RING(index)      (0x1000 + (index) * 32)
#define RING_ADDR            0x00
#define RING_SIZE            0x08
#define RING_HEAD            0x0C
#define RING_TAIL            0x10
#define RING_CTRL            0x14
#define RING_CREDITS         0x18

#define CONTROL_RESET   0x01
#define RING_CTRL_RESET 0x01

#define RING_CMD      0
#define RING_EVENT    1
#define RING_TX(port) ((port) * 2)
#define RING_RX(port) ((port) * 2 + 1)

#define COMP_DONE 0x8000

/// TLV types.
#define TLV_CMD_TYPE 1
#define TLV_CMD_INFO 2

#define CMD_GET_PORT_SETTINGS 1
#define CMD_FLOW_ADD          3
#define CMD_GROUP_ADD         7

#define TLV_PORT_PPORT   1
#define TLV_PORT_MACADDR 5

#define TLV_EVENT_TYPE     1
#define TLV_EVENT_INFO     2
#define EVENT_LINK_CHANGED 1
#define TLV_LINK_PPORT     1
#define TLV_LINK_LINKUP    2

#define TLV_RX_FRAG_ADDR    3
#define TLV_RX_FRAG_MAX_LEN 4
#define TLV_RX_FRAG_LEN     5

#define TLV_TX_FRAGS     5
#define TLV_TX_FRAG      1
#define TLV_TX_FRAG_ADDR 1
#define TLV_TX_FRAG_LEN  2

#define TLV_OF_TABLE_ID      1
#define TLV_OF_PRIORITY      2
#define TLV_OF_HARDTIME      3
#define TLV_OF_COOKIE        5
#define TLV_OF_IN_PPORT      6
#define TLV_OF_IN_PPORT_MASK 7
#define TLV_OF_OUT_PPORT     8
#define TLV_OF_GOTO_TABLE_ID 9
#define TLV_OF_GROUP_ID      10
#define TLV_OF_VLAN_ID       14
#define TLV_OF_VLAN_ID_MASK  15
#define TLV_OF_NEW_VLAN_ID   19
#define TLV_OF_ETHERTYPE     23
#define TLV_OF_POP_VLAN      59

#define TABLE_VLAN     10
#define TABLE_TERM_MAC 20
#define TABLE_ACL      60

#define GROUP_L2_INTERFACE(vlan, port) ((u32)(vlan) << 16 | (port))
#define INTERNAL_VLAN(port)            (0xF00 + (port))

#define PORTS_MAX 8
#define CMD_SLOTS 8
#define EVT_SLOTS 16
#define TX_SLOTS  32
#define RX_SLOTS  32
#define CMD_BUF   512
#define EVT_BUF   256
#define TLV_BUF   128
#define BUFFER    1536

struct desc
{
    __le64 buffer;
    __le64 cookie;
    __le16 buffer_size;
    __le16 tlv_size;
    __le16 reserved[5];
    __le16 comp_err;
};

struct switch_shared
{
    struct desc cmd[CMD_SLOTS];
    struct desc event[EVT_SLOTS];
    u8          cmd_buffers[CMD_SLOTS][CMD_BUF];
    u8          event_buffers[EVT_SLOTS][EVT_BUF];
};

struct port_shared
{
    struct desc tx[TX_SLOTS];
    struct desc rx[RX_SLOTS];
    u8          tx_tlvs[TX_SLOTS][TLV_BUF];
    u8          rx_tlvs[RX_SLOTS][TLV_BUF];
    u8          tx_buffers[TX_SLOTS][BUFFER];
    u8          rx_buffers[RX_SLOTS][BUFFER];
};

struct rocker;

struct rocker_port
{
    struct rocker      *sw;
    struct net_device  *netdev;
    struct napi_struct  napi;
    unsigned            pport;
    struct port_shared *shared;
    dma_addr_t          shared_dma;
    unsigned            tx_head, tx_clean, tx_busy;
    unsigned            rx_next;
    bool                open, flows;
};

struct rocker
{
    struct pci_dev       *pdev;
    void __iomem         *io;
    struct switch_shared *shared;
    dma_addr_t            shared_dma;
    unsigned              cmd_head, event_next;
    unsigned              ports;
    struct rocker_port   *port[PORTS_MAX];
    struct timer_list     timer;
};

static u32 r32(struct rocker *s, unsigned reg) { return ioread32((u8 __iomem *)s->io + reg); }

static u64 r64(struct rocker *s, unsigned reg) { return r32(s, reg) | (u64)r32(s, reg + 4) << 32; }

static void w32(struct rocker *s, unsigned reg, u32 v) { iowrite32(v, (u8 __iomem *)s->io + reg); }

static void w64(struct rocker *s, unsigned reg, u64 v)
{
    // Lower half first, as the guide asks.
    w32(s, reg, (u32)v);
    w32(s, reg + 4, (u32)(v >> 32));
}

static void ring_init(struct rocker *s, unsigned index, u64 address, unsigned size)
{
    w32(s, REG_RING(index) + RING_CTRL, RING_CTRL_RESET);
    w64(s, REG_RING(index) + RING_ADDR, address);
    w32(s, REG_RING(index) + RING_SIZE, size);
}

/// TLVs: a 4-byte type, a 2-byte length counting the 8-byte header, the value padded to 8 bytes.

static void tlv_put(u8 *buffer, unsigned *pos, u32 type, const void *value, u16 length)
{
    u8 *t = buffer + *pos;

    memcpy(t, &type, 4);

    u16 total = (u16)(8 + length);

    memcpy(t + 4, &total, 2);
    memset(t + 6, 0, 2);
    memcpy(t + 8, value, length);
    *pos += (8 + length + 7) & ~7U;
}

static void tlv_u8(u8 *b, unsigned *pos, u32 type, u8 v) { tlv_put(b, pos, type, &v, 1); }

static void tlv_u16(u8 *b, unsigned *pos, u32 type, u16 v) { tlv_put(b, pos, type, &v, 2); }

static void tlv_u32(u8 *b, unsigned *pos, u32 type, u32 v) { tlv_put(b, pos, type, &v, 4); }

static void tlv_u64(u8 *b, unsigned *pos, u32 type, u64 v) { tlv_put(b, pos, type, &v, 8); }

/** Starts a nested TLV: its header's position, which tlv_nest_end() completes. */
static unsigned tlv_nest_start(u8 *buffer, unsigned *pos, u32 type)
{
    unsigned start = *pos;

    memcpy(buffer + start, &type, 4);
    memset(buffer + start + 4, 0, 4);
    *pos += 8;
    return start;
}

static void tlv_nest_end(u8 *buffer, unsigned *pos, unsigned start)
{
    u16 length = (u16)(*pos - start);

    memcpy(buffer + start + 4, &length, 2);
}

/** Finds TLV @p type among those of @p length bytes at @p buffer: its value and length, or NULL. */
static const u8 *tlv_find(const u8 *buffer, unsigned length, u32 type, unsigned *value_length)
{
    unsigned pos = 0;

    while(pos + 8 <= length)
    {
        u32 t;
        u16 total;

        memcpy(&t, buffer + pos, 4);
        memcpy(&total, buffer + pos + 4, 2);

        if(total < 8 || pos + total > length) break;

        if(t == type)
        {
            *value_length = total - 8U;
            return buffer + pos + 8;
        }

        pos += (total + 7U) & ~7U;
    }

    return NULL;
}

/// Commands, one at a time.

static u64 switch_dma(struct rocker *s, const void *pointer)
{ return s->shared_dma + (dma_addr_t)((const u8 *)pointer - (const u8 *)s->shared); }

/** Runs the command whose TLVs are in the next command buffer: 0, or the switch's error. */
static int command(struct rocker *s, unsigned length, u8 **reply)
{
    unsigned     slot = s->cmd_head;
    struct desc *d    = &s->shared->cmd[slot];

    d->buffer      = cpu_to_le64(switch_dma(s, s->shared->cmd_buffers[slot]));
    d->cookie      = cpu_to_le64(slot);
    d->buffer_size = cpu_to_le16(CMD_BUF);
    d->tlv_size    = cpu_to_le16((u16)length);
    d->comp_err    = 0;
    wmb();

    s->cmd_head = (slot + 1) % CMD_SLOTS;
    w32(s, REG_RING(RING_CMD) + RING_HEAD, s->cmd_head);

    for(int i = 0; i < 100000 && !(le16_to_cpu(READ_ONCE(d->comp_err)) & COMP_DONE); i++) udelay(1);

    u16 status = le16_to_cpu(READ_ONCE(d->comp_err));

    w32(s, REG_RING(RING_CMD) + RING_CREDITS, 1);

    if(!(status & COMP_DONE)) return -ETIMEDOUT;

    if(reply) *reply = s->shared->cmd_buffers[slot];

    return status & 0x7FFF;
}

static u8 *command_buffer(struct rocker *s) { return s->shared->cmd_buffers[s->cmd_head]; }

/** Reads port @p pport's MAC address. */
static int get_port_mac(struct rocker *s, unsigned pport, u8 *mac)
{
    u8      *b   = command_buffer(s);
    unsigned pos = 0;

    memset(b, 0, CMD_BUF);
    tlv_u16(b, &pos, TLV_CMD_TYPE, CMD_GET_PORT_SETTINGS);

    unsigned nest = tlv_nest_start(b, &pos, TLV_CMD_INFO);

    tlv_u32(b, &pos, TLV_PORT_PPORT, pport);
    tlv_nest_end(b, &pos, nest);

    u8 *reply;
    int r = command(s, pos, &reply);

    if(r) return r;

    unsigned  length;
    const u8 *info = tlv_find(reply, CMD_BUF, TLV_CMD_INFO, &length);
    const u8 *address;
    unsigned  address_length;

    if(!info || !(address = tlv_find(info, length, TLV_PORT_MACADDR, &address_length)) || address_length != ETH_ALEN)
        return -EIO;

    memcpy(mac, address, ETH_ALEN);
    return 0;
}

/** Starts an OF-DPA command's TLVs: the command and its info nest, which the caller fills and closes. */
static u8 *of_dpa_start(struct rocker *s, u16 cmd, unsigned *pos, unsigned *nest)
{
    u8 *b = command_buffer(s);

    memset(b, 0, CMD_BUF);
    *pos = 0;
    tlv_u16(b, pos, TLV_CMD_TYPE, cmd);
    *nest = tlv_nest_start(b, pos, TLV_CMD_INFO);
    return b;
}

static void flow_header(u8 *b, unsigned *pos, u16 table, u64 cookie)
{
    tlv_u16(b, pos, TLV_OF_TABLE_ID, table);
    tlv_u32(b, pos, TLV_OF_PRIORITY, 1);
    tlv_u32(b, pos, TLV_OF_HARDTIME, 0);
    tlv_u64(b, pos, TLV_OF_COOKIE, cookie);
}

/** Sends everything that comes in on port @p pport to the CPU: a group and two flows. */
static int add_port_flows(struct rocker *s, unsigned pport)
{
    u16      vlan  = INTERNAL_VLAN(pport);
    u32      group = GROUP_L2_INTERFACE(vlan, 0);
    unsigned pos, nest;
    u8      *b;
    int      r;

    // The L2 interface group out of the CPU port, the VLAN popped.
    b = of_dpa_start(s, CMD_GROUP_ADD, &pos, &nest);
    tlv_u32(b, &pos, TLV_OF_GROUP_ID, group);
    tlv_u32(b, &pos, TLV_OF_OUT_PPORT, 0);
    tlv_u8(b, &pos, TLV_OF_POP_VLAN, 1);
    tlv_nest_end(b, &pos, nest);

    // A group left from an earlier opening is there already (17, EEXIST).
    if((r = command(s, pos, NULL)) && r != 17) return r;

    // The port's untagged frames get its VLAN, and go on to termination MAC, bridging, then ACL.
    b = of_dpa_start(s, CMD_FLOW_ADD, &pos, &nest);
    flow_header(b, &pos, TABLE_VLAN, (u64)pport << 8 | TABLE_VLAN);
    tlv_u32(b, &pos, TLV_OF_IN_PPORT, pport);
    tlv_u16(b, &pos, TLV_OF_VLAN_ID, 0);
    tlv_u16(b, &pos, TLV_OF_VLAN_ID_MASK, 0xFFFF);
    tlv_u16(b, &pos, TLV_OF_GOTO_TABLE_ID, TABLE_TERM_MAC);
    tlv_u16(b, &pos, TLV_OF_NEW_VLAN_ID, htons(vlan));
    tlv_nest_end(b, &pos, nest);

    if((r = command(s, pos, NULL)) && r != 17) return r;

    // Everything on that VLAN goes to the group.
    b = of_dpa_start(s, CMD_FLOW_ADD, &pos, &nest);
    flow_header(b, &pos, TABLE_ACL, (u64)pport << 8 | TABLE_ACL);
    tlv_u32(b, &pos, TLV_OF_IN_PPORT, pport);
    tlv_u32(b, &pos, TLV_OF_IN_PPORT_MASK, 0xFFFFFFFF);
    tlv_u16(b, &pos, TLV_OF_ETHERTYPE, 0);
    tlv_u16(b, &pos, TLV_OF_VLAN_ID, htons(vlan));
    tlv_u16(b, &pos, TLV_OF_VLAN_ID_MASK, htons(0x0FFF));
    tlv_u32(b, &pos, TLV_OF_GROUP_ID, group);
    tlv_nest_end(b, &pos, nest);

    if((r = command(s, pos, NULL)) && r != 17) return r;

    return 0;
}

/// A port's rings.

static u64 port_dma(struct rocker_port *p, const void *pointer)
{ return p->shared_dma + (dma_addr_t)((const u8 *)pointer - (const u8 *)p->shared); }

/** Puts receive descriptor @p slot back: its TLVs say where the frame goes. */
static void rx_give(struct rocker_port *p, unsigned slot)
{
    struct desc *d   = &p->shared->rx[slot];
    u8          *b   = p->shared->rx_tlvs[slot];
    unsigned     pos = 0;

    memset(b, 0, TLV_BUF);
    tlv_u64(b, &pos, TLV_RX_FRAG_ADDR, port_dma(p, p->shared->rx_buffers[slot]));
    tlv_u16(b, &pos, TLV_RX_FRAG_MAX_LEN, BUFFER);

    d->buffer      = cpu_to_le64(port_dma(p, b));
    d->cookie      = cpu_to_le64(slot);
    d->buffer_size = cpu_to_le16(TLV_BUF);
    d->tlv_size    = cpu_to_le16((u16)pos);
    wmb();
    WRITE_ONCE(d->comp_err, 0);
}

static void set_link(struct rocker_port *p, bool up)
{
    if(up && !netif_carrier_ok(p->netdev))
        netif_carrier_on(p->netdev);
    else if(!up && netif_carrier_ok(p->netdev))
        netif_carrier_off(p->netdev);
}

static void reclaim_tx(struct rocker_port *p)
{
    while(p->tx_busy)
    {
        struct desc *d = &p->shared->tx[p->tx_clean];
        u16          c = le16_to_cpu(READ_ONCE(d->comp_err));

        if(!(c & COMP_DONE)) break;

        if(c & 0x7FFF)
            p->netdev->stats.tx_errors++;
        else
            p->netdev->stats.tx_packets++;

        p->tx_clean = (p->tx_clean + 1) % TX_SLOTS;
        p->tx_busy--;
        w32(p->sw, REG_RING(RING_TX(p->pport)) + RING_CREDITS, 1);
    }

    if(netif_queue_stopped(p->netdev) && p->tx_busy < TX_SLOTS - 1) netif_wake_queue(p->netdev);
}

static int rocker_poll(struct napi_struct *napi, int budget)
{
    struct rocker_port *p    = container_of(napi, struct rocker_port, napi);
    int                 done = 0;

    reclaim_tx(p);

    while(done < budget)
    {
        struct desc *d = &p->shared->rx[p->rx_next];
        u16          c = le16_to_cpu(READ_ONCE(d->comp_err));

        if(!(c & COMP_DONE)) break;

        rmb();

        unsigned  value_length;
        const u8 *v =
            tlv_find(p->shared->rx_tlvs[p->rx_next], le16_to_cpu(d->tlv_size), TLV_RX_FRAG_LEN, &value_length);
        u16 length = 0;

        if(v && value_length == 2) memcpy(&length, v, 2);

        if((c & 0x7FFF) || length < ETH_HLEN || length > BUFFER)
            p->netdev->stats.rx_errors++;
        else
        {
            struct sk_buff *skb = netdev_alloc_skb_ip_align(p->netdev, length);

            if(skb)
            {
                skb_put_data(skb, p->shared->rx_buffers[p->rx_next], length);
                skb->protocol = eth_type_trans(skb, p->netdev);
                p->netdev->stats.rx_packets++;
                p->netdev->stats.rx_bytes += length;
                napi_gro_receive(napi, skb);
            }
            else
                p->netdev->stats.rx_dropped++;
        }

        rx_give(p, p->rx_next);
        p->rx_next = (p->rx_next + 1) % RX_SLOTS;
        done++;
    }

    if(done)
    {
        // The ring is kept full but one: its head is the slot before the next one to look at.
        w32(p->sw, REG_RING(RING_RX(p->pport)) + RING_HEAD, (p->rx_next + RX_SLOTS - 1) % RX_SLOTS);
        w32(p->sw, REG_RING(RING_RX(p->pport)) + RING_CREDITS, (u32)done);
    }

    if(done < budget) napi_complete_done(napi, done);

    return done;
}

/** The switch's events: links that changed. */
static void poll_events(struct rocker *s)
{
    for(;;)
    {
        struct desc *d = &s->shared->event[s->event_next];
        u16          c = le16_to_cpu(READ_ONCE(d->comp_err));

        if(!(c & COMP_DONE)) break;

        rmb();

        const u8 *b = s->shared->event_buffers[s->event_next];
        unsigned  length, info_length, n;
        const u8 *type = tlv_find(b, le16_to_cpu(d->tlv_size), TLV_EVENT_TYPE, &length);
        const u8 *info = tlv_find(b, le16_to_cpu(d->tlv_size), TLV_EVENT_INFO, &info_length);
        u16       t    = 0;

        if(type && length == 2) memcpy(&t, type, 2);

        if(t == EVENT_LINK_CHANGED && info)
        {
            const u8 *port  = tlv_find(info, info_length, TLV_LINK_PPORT, &n);
            const u8 *up    = tlv_find(info, info_length, TLV_LINK_LINKUP, &n);
            u32       pport = 0;

            if(port) memcpy(&pport, port, 4);

            if(up && pport >= 1 && pport <= s->ports && s->port[pport - 1] && s->port[pport - 1]->open)
                set_link(s->port[pport - 1], *up);
        }

        d->tlv_size = 0;
        wmb();
        WRITE_ONCE(d->comp_err, 0);
        w32(s, REG_RING(RING_EVENT) + RING_HEAD, s->event_next);
        s->event_next = (s->event_next + 1) % EVT_SLOTS;
        w32(s, REG_RING(RING_EVENT) + RING_CREDITS, 1);
    }
}

/** Each millisecond: the events, and a poll for each open port with something done. */
static void rocker_tick(struct timer_list *timer)
{
    struct rocker *s = from_timer(s, timer, timer);

    poll_events(s);

    for(unsigned i = 0; i < s->ports; i++)
    {
        struct rocker_port *p = s->port[i];

        if(!p || !p->open) continue;

        bool rx = le16_to_cpu(READ_ONCE(p->shared->rx[p->rx_next].comp_err)) & COMP_DONE;
        bool tx = p->tx_busy && (le16_to_cpu(READ_ONCE(p->shared->tx[p->tx_clean].comp_err)) & COMP_DONE);

        if(rx || tx) napi_schedule(&p->napi);
    }

    mod_timer(&s->timer, jiffies + 1);
}

static netdev_tx_t rocker_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct rocker_port *p = netdev_priv(netdev);

    reclaim_tx(p);

    if(skb->len > BUFFER)
    {
        netdev->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }

    if(p->tx_busy >= TX_SLOTS - 1)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    unsigned     slot   = p->tx_head;
    struct desc *d      = &p->shared->tx[slot];
    u8          *b      = p->shared->tx_tlvs[slot];
    u8          *buffer = p->shared->tx_buffers[slot];
    unsigned     length = skb->len < ETH_ZLEN ? ETH_ZLEN : skb->len;
    unsigned     pos    = 0;

    memcpy(buffer, skb->data, skb->len);

    if(length > skb->len) memset(buffer + skb->len, 0, length - skb->len);

    dev_consume_skb_any(skb);

    memset(b, 0, TLV_BUF);

    unsigned frags = tlv_nest_start(b, &pos, TLV_TX_FRAGS);
    unsigned frag  = tlv_nest_start(b, &pos, TLV_TX_FRAG);

    tlv_u64(b, &pos, TLV_TX_FRAG_ADDR, port_dma(p, buffer));
    tlv_u16(b, &pos, TLV_TX_FRAG_LEN, (u16)length);
    tlv_nest_end(b, &pos, frag);
    tlv_nest_end(b, &pos, frags);

    d->buffer      = cpu_to_le64(port_dma(p, b));
    d->cookie      = cpu_to_le64(slot);
    d->buffer_size = cpu_to_le16(TLV_BUF);
    d->tlv_size    = cpu_to_le16((u16)pos);
    d->comp_err    = 0;
    wmb();

    p->tx_head = (slot + 1) % TX_SLOTS;
    p->tx_busy++;
    p->netdev->stats.tx_bytes += length;
    w32(p->sw, REG_RING(RING_TX(p->pport)) + RING_HEAD, p->tx_head);

    if(p->tx_busy >= TX_SLOTS - 1) netif_stop_queue(netdev);

    return NETDEV_TX_OK;
}

static void set_port_enable(struct rocker *s, unsigned pport, bool on)
{
    u64 enabled = r64(s, REG_PORT_PHYS_ENABLE);

    enabled = on ? enabled | 1ULL << pport : enabled & ~(1ULL << pport);
    w64(s, REG_PORT_PHYS_ENABLE, enabled);
}

static int rocker_open(struct net_device *netdev)
{
    struct rocker_port *p = netdev_priv(netdev);
    struct rocker      *s = p->sw;

    if(!p->flows)
    {
        int r = add_port_flows(s, p->pport);

        if(r)
        {
            netdev_err(netdev, "the switch refuses the port's flows (error %d)", r);
            return -EIO;
        }

        p->flows = true;
    }

    ring_init(s, RING_TX(p->pport), port_dma(p, p->shared->tx), TX_SLOTS);
    ring_init(s, RING_RX(p->pport), port_dma(p, p->shared->rx), RX_SLOTS);

    for(unsigned i = 0; i < RX_SLOTS; i++) rx_give(p, i);

    p->tx_head = p->tx_clean = p->tx_busy = p->rx_next = 0;
    w32(s, REG_RING(RING_RX(p->pport)) + RING_HEAD, RX_SLOTS - 1);

    napi_enable(&p->napi);
    netif_start_queue(netdev);
    p->open = true;
    set_port_enable(s, p->pport, true);
    set_link(p, r64(s, REG_PORT_PHYS_LINK) & 1ULL << p->pport);
    return 0;
}

static int rocker_stop(struct net_device *netdev)
{
    struct rocker_port *p = netdev_priv(netdev);

    set_port_enable(p->sw, p->pport, false);
    p->open = false;
    netif_stop_queue(netdev);
    napi_disable(&p->napi);
    netif_carrier_off(netdev);
    return 0;
}

static const struct net_device_ops rocker_ops = {
    .ndo_open       = rocker_open,
    .ndo_stop       = rocker_stop,
    .ndo_start_xmit = rocker_xmit,
};

static void free_switch(struct rocker *s)
{
    for(unsigned i = 0; i < PORTS_MAX; i++)
    {
        struct rocker_port *p = s->port[i];

        if(!p) continue;

        if(p->shared) dma_free_coherent(&s->pdev->dev, sizeof(struct port_shared), p->shared, p->shared_dma);

        free_netdev(p->netdev);
    }

    if(s->shared) dma_free_coherent(&s->pdev->dev, sizeof(struct switch_shared), s->shared, s->shared_dma);

    kfree(s);
}

static int rocker_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    (void)id;

    if(pci_enable_device(pdev)) return -ENODEV;

    pci_set_master(pdev);

    struct rocker *s = kzalloc(sizeof(*s), GFP_KERNEL);

    if(!s) return -ENOMEM;

    s->pdev = pdev;
    s->io   = pci_iomap(pdev, 0, 0x2000);
    pci_set_drvdata(pdev, s);

    if(!s->io || !(s->shared = dma_alloc_coherent(&pdev->dev, sizeof(*s->shared), &s->shared_dma, GFP_KERNEL)))
    {
        free_switch(s);
        return -ENOMEM;
    }

    w32(s, REG_CONTROL, CONTROL_RESET);
    mdelay(10);

    ring_init(s, RING_CMD, switch_dma(s, s->shared->cmd), CMD_SLOTS);
    ring_init(s, RING_EVENT, switch_dma(s, s->shared->event), EVT_SLOTS);

    // The event ring is given all its buffers but one.
    for(unsigned i = 0; i < EVT_SLOTS; i++)
    {
        struct desc *d = &s->shared->event[i];

        d->buffer      = cpu_to_le64(switch_dma(s, s->shared->event_buffers[i]));
        d->buffer_size = cpu_to_le16(EVT_BUF);
    }

    wmb();
    w32(s, REG_RING(RING_EVENT) + RING_HEAD, EVT_SLOTS - 1);

    s->ports = min(r32(s, REG_PORT_PHYS_COUNT), (u32)PORTS_MAX);

    unsigned registered = 0;

    for(unsigned i = 0; i < s->ports; i++)
    {
        struct net_device *netdev = alloc_etherdev(sizeof(struct rocker_port));

        if(!netdev) break;

        struct rocker_port *p = netdev_priv(netdev);
        u8                  mac[ETH_ALEN];

        p->sw      = s;
        p->netdev  = netdev;
        p->pport   = i + 1;
        s->port[i] = p;
        SET_NETDEV_DEV(netdev, &pdev->dev);

        if(!(p->shared = dma_alloc_coherent(&pdev->dev, sizeof(struct port_shared), &p->shared_dma, GFP_KERNEL))) break;

        if(get_port_mac(s, p->pport, mac) == 0 && is_valid_ether_addr(mac))
            eth_hw_addr_set(netdev, mac);
        else
            eth_hw_addr_random(netdev);

        netdev->netdev_ops = &rocker_ops;
        netdev->dos64_card = "QEMU rocker switch port";
        netif_napi_add(netdev, &p->napi, rocker_poll);
        netif_carrier_off(netdev);

        if(register_netdev(netdev) == 0) registered++;
    }

    if(!registered)
    {
        dev_err(&pdev->dev, "no port of the switch could be registered");
        free_switch(s);
        return -ENODEV;
    }

    timer_setup(&s->timer, rocker_tick, 0);
    mod_timer(&s->timer, jiffies + 1);
    return 0;
}

static void rocker_remove(struct pci_dev *pdev)
{
    struct rocker *s = pci_get_drvdata(pdev);

    del_timer(&s->timer);

    for(unsigned i = 0; i < s->ports; i++)
        if(s->port[i]) unregister_netdev(s->port[i]->netdev);

    w32(s, REG_CONTROL, CONTROL_RESET);
    free_switch(s);
}

static const struct pci_device_id rocker_ids[] = {
    {PCI_DEVICE(0x1B36, 0x0006)},  // QEMU's rocker
    {0},
};

MODULE_DEVICE_TABLE(pci, rocker_ids);

static struct pci_driver rocker_driver = {
    .name     = DRV_NAME,
    .id_table = rocker_ids,
    .probe    = rocker_probe,
    .remove   = rocker_remove,
};

module_pci_driver(rocker_driver);