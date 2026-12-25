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
 * @file usbnet.c
 * @brief The common part of the USB network modules (D139): USBNET.SYS's devices of the CDC-ECM and CDC-NCM classes
 * and those that speak RNDIS, QEMU's usb-net and Android's Personal Hotspot over USB among them; IPHETH.SYS's iPhones'
 * USB tethering; and what the vendors' modules (ASIX.SYS, AX88179.SYS, RTL8152.SYS) share.
 *
 * Written from the USB CDC ECM specification, Microsoft's Remote NDIS specification and the USB CDC specification, on
 * DOS64's Linux driver interface (D128) and the kernel's USB interface for drivers (D138): Linux's rndis_host is
 * GPL-2.0-only, so it is not ported. The driver registers with the USB core and stays loaded with no device there,
 * taking each RNDIS device as it is plugged in: its control interface, then its CDC data interface, whose bulk
 * endpoints carry the frames.
 *
 * CDC-ECM devices give their address as a string descriptor their Ethernet functional descriptor names; their data
 * interface's endpoints are in its alternate setting 1, which is selected, and their frames are bare, one a
 * transfer. The kernel chooses a device's configuration without RNDIS when it has one (D138).
 *
 * CDC-NCM devices, written from the USB CDC NCM specification, are found and addressed as CDC-ECM ones are, but their
 * transfers are NCM transfer blocks: an NTH16 header, then NDP16 tables of where each frame is. The device's NTB
 * parameters are read and the largest block it may send is set to what a receive slot holds, before the data
 * interface's alternate setting 1 is selected; each frame goes out alone in a block of its own.
 *
 * iPhones tether through Apple's own USB Ethernet interface (FF/FD/01), which the kernel's choice of configuration
 * brings out (D138): its endpoints are in its alternate setting 1, vendor requests to it give the address and say
 * whether Personal Hotspot is on (asked each second), frames go out bare, and each comes in alone behind 2 bytes of
 * padding, in a transfer of at most 1516 bytes. The facts of the protocol are from Linux's ipheth driver, whose code
 * is not used.
 *
 * RNDIS's messages go through the control interface's encapsulated commands and responses: INITIALIZE, a QUERY of the
 * address, and a SET of the packet filter, after which the device passes frames, each behind a 44-byte header.
 * The bulk IN endpoint is kept listening, and what it gives is copied into a ring in the interrupt and taken apart in
 * the poll. Frames are sent with a waited bulk OUT transfer.
 *
 * Unplugging a device brings its interface down and frees what it held without a crash: the listening endpoint's
 * callback reaches the device through its slot in a table, which the disconnect empties with interrupts off, and the
 * memory is freed by deferred work queued after any poll already queued, which then finds NAPI disabled.
 */

#define DRV_NAME "usbnet"

#include <linux/module.h>

#include "usbnet.h"

/// CDC requests and RNDIS messages.
#define REQUEST_OUT_INTERFACE     0x21
#define REQUEST_IN_INTERFACE      0xA1
#define SEND_ENCAPSULATED_COMMAND 0x00
#define GET_ENCAPSULATED_RESPONSE 0x01

#define RNDIS_PACKET_MSG     0x00000001
#define RNDIS_INITIALIZE_MSG 0x00000002
#define RNDIS_QUERY_MSG      0x00000004
#define RNDIS_SET_MSG        0x00000005
#define RNDIS_COMPLETION     0x80000000
#define RNDIS_STATUS_SUCCESS 0

#define OID_GEN_MEDIA_CONNECT_STATUS  0x00010114
#define OID_GEN_CURRENT_PACKET_FILTER 0x0001010E
#define OID_802_3_PERMANENT_ADDRESS   0x01010101

#define APPLE_GET_MAC       0x00
#define APPLE_CARRIER_CHECK 0x45
#define APPLE_CARRIER_ON    0x04
#define APPLE_TRANSFER      16384  ///< 2 bytes of padding and the largest frame, or an NCM transfer block.

#define SET_ETHERNET_PACKET_FILTER 0x43
#define ECM_PROMISCUOUS            0x01
#define ECM_ALL_MULTICAST          0x02
#define ECM_DIRECTED               0x04
#define ECM_BROADCAST              0x08

#define GET_NTB_PARAMETERS 0x80
#define SET_NTB_FORMAT     0x84
#define SET_NTB_INPUT_SIZE 0x86
#define NCM_NTH16          0x484D434E  ///< "NCMH"
#define NCM_NDP16          0x304D434E  ///< "NCM0", without CRCs.
#define NCM_NTH16_LENGTH   12
#define NCM_NDP16_LENGTH   16  ///< The table with one frame and the entry that ends it.

#define FILTER_DIRECTED      0x01
#define FILTER_MULTICAST     0x02
#define FILTER_ALL_MULTICAST 0x04
#define FILTER_BROADCAST     0x08
#define FILTER_PROMISCUOUS   0x20

#define PACKET_HEADER 44
#define TRANSFER      USBNET_TRANSFER  ///< What INITIALIZE tells an RNDIS device.
#define RX_SLOTS      USBNET_RX_SLOTS
#define DEVICES_MAX   4

static struct usbnet *devices[DEVICES_MAX];

#define get16 usbnet_get16
#define get32 usbnet_get32
#define put16 usbnet_put16
#define put32 usbnet_put32

/**
 * Sends RNDIS message @p message of @p length bytes and waits for its completion, which goes to u->response: its
 * length, or a negative error.
 */
static int rndis_command(struct usbnet *u, u8 *message, unsigned length)
{
    u32 id = ++u->request_id;

    put32(message + 8, id);

    if(dos64k_usb_control(u->usb, REQUEST_OUT_INTERFACE, SEND_ENCAPSULATED_COMMAND, 0, u->control_interface, message,
                          (u16)length) < 0)
        return -EIO;

    // The device has the answer when it says so on its interrupt endpoint; asking until it is there does as well.
    for(int i = 0; i < 200; i++)
    {
        int got = dos64k_usb_control(u->usb, REQUEST_IN_INTERFACE, GET_ENCAPSULATED_RESPONSE, 0, u->control_interface,
                                     u->response, sizeof(u->response));

        if(got >= 16 && (get32(u->response) & RNDIS_COMPLETION) && get32(u->response + 8) == id)
            return get32(u->response + 12) == RNDIS_STATUS_SUCCESS ? got : -EIO;

        mdelay(5);
    }

    return -ETIMEDOUT;
}

static int rndis_initialize(struct usbnet *u)
{
    u8 m[24] = {0};

    put32(m, RNDIS_INITIALIZE_MSG);
    put32(m + 4, sizeof(m));
    put32(m + 12, 1);  // Version 1.0.
    put32(m + 16, 0);
    put32(m + 20, TRANSFER);
    return rndis_command(u, m, sizeof(m)) < 0 ? -EIO : 0;
}

/** Queries @p oid: the information's length and where it is in u->response, or a negative error. */
static int rndis_query(struct usbnet *u, u32 oid, const u8 **information)
{
    // With an empty buffer of 48 bytes after the request, as hosts send it: devices refuse a query without one.
    u8 m[28 + 48] = {0};

    put32(m, RNDIS_QUERY_MSG);
    put32(m + 4, sizeof(m));
    put32(m + 12, oid);
    put32(m + 16, 48);
    put32(m + 20, 20);  // The buffer's offset, counted from the request's ID.

    int got = rndis_command(u, m, sizeof(m));

    if(got < 24) return -EIO;

    u32 length = get32(u->response + 16), offset = get32(u->response + 20);

    if(8 + offset + length > (u32)got) return -EIO;

    *information = u->response + 8 + offset;
    return (int)length;
}

static int rndis_set32(struct usbnet *u, u32 oid, u32 value)
{
    u8 m[32] = {0};

    put32(m, RNDIS_SET_MSG);
    put32(m + 4, sizeof(m));
    put32(m + 12, oid);
    put32(m + 16, 4);
    put32(m + 20, 20);
    put32(m + 28, value);
    return rndis_command(u, m, sizeof(m)) < 0 ? -EIO : 0;
}

static u32 packet_filter(struct usbnet *u)
{
    // Every multicast group passes: the stack sorts them out.
    return FILTER_DIRECTED | FILTER_BROADCAST | FILTER_MULTICAST | FILTER_ALL_MULTICAST |
           (u->netdev->flags & IFF_PROMISC ? FILTER_PROMISCUOUS : 0);
}

/** Each bulk IN transfer, in the interrupt: copied into the ring for the poll. The context is the device's slot. */
static void received(void *context, const uint8_t *data, uint32_t length)
{
    struct usbnet *u = *(struct usbnet *volatile *)context;

    if(!u || !u->up || length == 0) return;

    unsigned next = (u->rx_head + 1) % RX_SLOTS;

    if(next == u->rx_tail || length > u->rx_size)
    {
        u->netdev->stats.rx_dropped++;
        return;
    }

    memcpy(u->rx + u->rx_head * u->rx_size, data, length);
    u->rx_length[u->rx_head] = length;
    wmb();
    u->rx_head = next;
    napi_schedule(&u->napi);
}

/** Each status of a chip's interrupt IN endpoint, in the interrupt. The context is the device's slot. */
static void status_received(void *context, const uint8_t *data, uint32_t length)
{
    struct usbnet *u = *(struct usbnet *volatile *)context;

    if(u && u->up && u->chip && u->chip->status) u->chip->status(u, data, length);
}

void usbnet_deliver(struct usbnet *u, struct napi_struct *napi, const u8 *frame, u32 length)
{

    (void)napi;  // The interface's napi_gro_receive() hands frames on whatever the poll.

    if(length < ETH_HLEN || length > ETH_FRAME_LEN)
    {
        u->netdev->stats.rx_errors++;
        return;
    }

    struct sk_buff *skb = netdev_alloc_skb_ip_align(u->netdev, length);

    if(!skb)
    {
        u->netdev->stats.rx_dropped++;
        return;
    }

    if(!u->logged_rx)
    {
        netdev_info(u->netdev, "first frame received, %u bytes", (unsigned)length);
        u->logged_rx = true;
    }

    skb_put_data(skb, frame, length);
    skb->protocol = eth_type_trans(skb, u->netdev);
    u->netdev->stats.rx_packets++;
    u->netdev->stats.rx_bytes += length;
    napi_gro_receive(napi, skb);
}

/** Takes the frames out of an NCM transfer block: its NTH16 header, then each NDP16 table it chains. */
static void ncm_receive(struct usbnet *u, struct napi_struct *napi, const u8 *t, u32 length)
{
    if(length < NCM_NTH16_LENGTH || get32(t) != NCM_NTH16 || get16(t + 4) != NCM_NTH16_LENGTH)
    {
        u->netdev->stats.rx_errors++;
        return;
    }

    u32 block = get16(t + 8);

    if(block && block < length) length = block;

    // Each table is followed at most once: a loop of tables ends when the count runs out.
    u32 ndp = get16(t + 10);

    for(int tables = 0; ndp && tables < 8; tables++)
    {
        if(ndp + 8 > length || get32(t + ndp) != NCM_NDP16)
        {
            u->netdev->stats.rx_errors++;
            return;
        }

        u32 end = ndp + get16(t + ndp + 4);

        if(end > length) end = length;

        for(u32 at = ndp + 8; at + 4 <= end; at += 4)
        {
            u32 index = get16(t + at), size = get16(t + at + 2);

            if(!index || !size) break;

            if(index + size > length)
            {
                u->netdev->stats.rx_errors++;
                break;
            }

            usbnet_deliver(u, napi, t + index, size);
        }

        ndp = get16(t + ndp + 6);
    }
}

/** Puts a frame in an NCM transfer block at u->tx: the block's length, or 0 when it does not fit. */
static unsigned ncm_wrap(struct usbnet *u, const u8 *frame, unsigned length)
{
    unsigned alignment = u->ncm_out_alignment ? u->ncm_out_alignment : 4;
    unsigned ndp       = (NCM_NTH16_LENGTH + alignment - 1) / alignment * alignment;
    unsigned divisor   = u->ncm_out_divisor ? u->ncm_out_divisor : 4;
    unsigned at        = ndp + NCM_NDP16_LENGTH;

    // The frame starts where the device wants it: at a multiple of the divisor, plus the remainder.
    at += (divisor + u->ncm_out_remainder % divisor - at % divisor) % divisor;

    unsigned block = at + length;

    // A block of whole packets would need a short one after it: a byte more, inside the block, ends it.
    if(u->out_max_packet && block % u->out_max_packet == 0) block++;

    if(block > sizeof(u->tx) || (u->ncm_out_max && block > u->ncm_out_max)) return 0;

    memset(u->tx, 0, at);
    put32(u->tx, NCM_NTH16);
    put16(u->tx + 4, NCM_NTH16_LENGTH);
    put16(u->tx + 6, u->ncm_sequence++);
    put16(u->tx + 8, (u16)block);
    put16(u->tx + 10, (u16)ndp);
    put32(u->tx + ndp, NCM_NDP16);
    put16(u->tx + ndp + 4, NCM_NDP16_LENGTH);
    put16(u->tx + ndp + 8, (u16)at);
    put16(u->tx + ndp + 10, (u16)length);
    memcpy(u->tx + at, frame, length);

    if(block > at + length) u->tx[at + length] = 0;

    return block;
}

static int usbnet_poll(struct napi_struct *napi, int budget)
{
    struct usbnet *u    = container_of(napi, struct usbnet, napi);
    int            done = 0;

    while(done < budget && u->rx_tail != u->rx_head)
    {
        const u8 *t      = u->rx + u->rx_tail * u->rx_size;
        u32       length = u->rx_length[u->rx_tail];

        rmb();

        if(u->chip)
        {
            u->chip->receive(u, napi, t, length);
            u->rx_tail = (u->rx_tail + 1) % RX_SLOTS;
            done++;
            continue;
        }

        if(u->apple)
        {
            // An iPhone that frames in NCM's transfer blocks, as iOS does on recent iPhones, starts each with NTH16's
            // signature; others send a frame behind 2 bytes of padding.
            if(length >= 4 && get32(t) == NCM_NTH16)
                ncm_receive(u, napi, t, length);
            else if(length > 2)
                usbnet_deliver(u, napi, t + 2, length - 2);

            u->rx_tail = (u->rx_tail + 1) % RX_SLOTS;
            done++;
            continue;
        }

        if(u->ncm)
        {
            ncm_receive(u, napi, t, length);
            u->rx_tail = (u->rx_tail + 1) % RX_SLOTS;
            done++;
            continue;
        }

        if(u->ecm)
        {
            usbnet_deliver(u, napi, t, length);
            u->rx_tail = (u->rx_tail + 1) % RX_SLOTS;
            done++;
            continue;
        }

        // A transfer may hold several packet messages, one after the other.
        for(u32 at = 0; at + PACKET_HEADER <= length;)
        {
            u32 type = get32(t + at), size = get32(t + at + 4);
            u32 offset = get32(t + at + 8), frame = get32(t + at + 12);

            if(size < PACKET_HEADER || at + size > length) break;

            if(type == RNDIS_PACKET_MSG && 8 + offset + frame <= size)
                usbnet_deliver(u, napi, t + at + 8 + offset, frame);
            else if(type == RNDIS_PACKET_MSG)
                u->netdev->stats.rx_errors++;

            at += size;
        }

        u->rx_tail = (u->rx_tail + 1) % RX_SLOTS;
        done++;
    }

    if(done < budget) napi_complete_done(napi, done);

    return done;
}

static netdev_tx_t usbnet_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct usbnet *u = netdev_priv(netdev);

    if(skb->len > ETH_FRAME_LEN || !u->up)
    {
        netdev->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }

    unsigned header = u->ecm || u->ncm || u->apple ? 0 : PACKET_HEADER;
    unsigned length = header + skb->len;
    unsigned transfer;

    if(u->ncm || u->chip)
    {
        transfer = u->chip ? u->chip->wrap(u, skb->data, skb->len) : ncm_wrap(u, skb->data, skb->len);
        dev_consume_skb_any(skb);

        if(!transfer)
        {
            netdev->stats.tx_dropped++;
            return NETDEV_TX_OK;
        }

        goto send;
    }

    if(header)
    {
        memset(u->tx, 0, PACKET_HEADER);
        put32(u->tx, RNDIS_PACKET_MSG);
        put32(u->tx + 4, length);
        put32(u->tx + 8, PACKET_HEADER - 8);
        put32(u->tx + 12, skb->len);
    }

    memcpy(u->tx + header, skb->data, skb->len);
    dev_consume_skb_any(skb);

    // A transfer of whole packets would need a short one after it: a byte more, beyond the message, ends it. An iPhone
    // takes each frame as it is.
    transfer = length;

    if(!u->apple && u->out_max_packet && transfer % u->out_max_packet == 0) u->tx[transfer++] = 0;

send:;
    int sent = dos64k_usb_transfer(u->usb, u->out, u->tx, transfer, 1000);

    if(sent < 0)
    {
        netdev->stats.tx_errors++;

        if(netdev->stats.tx_errors <= 3 || netdev->stats.tx_errors % 100 == 0)
            netdev_err(netdev, "the device takes no frame on bulk OUT endpoint %02x (%s), %lu lost so far", u->out,
                       sent == -2 ? "timeout" : "error", (unsigned long)netdev->stats.tx_errors);
    }
    else
    {
        netdev->stats.tx_packets++;
        netdev->stats.tx_bytes += length - header;
    }

    return NETDEV_TX_OK;
}

static int ecm_set_filter(struct usbnet *u)
{
    u16 filter =
        ECM_DIRECTED | ECM_BROADCAST | ECM_ALL_MULTICAST | (u->netdev->flags & IFF_PROMISC ? ECM_PROMISCUOUS : 0);

    return dos64k_usb_control(u->usb, REQUEST_OUT_INTERFACE, SET_ETHERNET_PACKET_FILTER, filter, u->control_interface,
                              NULL, 0) < 0
               ? -EIO
               : 0;
}

static void usbnet_set_rx_mode(struct net_device *netdev)
{
    struct usbnet *u = netdev_priv(netdev);

    if(!u->up || u->apple) return;

    if(u->chip)
    {
        u->chip->set_rx_mode(u);
        return;
    }

    if(u->ecm || u->ncm)
        ecm_set_filter(u);
    else
        rndis_set32(u, OID_GEN_CURRENT_PACKET_FILTER, packet_filter(u));
}

static int usbnet_open(struct net_device *netdev)
{
    struct usbnet *u = netdev_priv(netdev);

    napi_enable(&u->napi);
    netif_start_queue(netdev);
    return 0;
}

static int usbnet_stop(struct net_device *netdev)
{
    struct usbnet *u = netdev_priv(netdev);

    netif_stop_queue(netdev);
    napi_disable(&u->napi);
    return 0;
}

/**
 * Another address, as NET.CFG's NODE ADDRESS gives it. A vendor's chip takes frames for the address it is told, so it
 * is told the new one, or keeps its own when it cannot be; the classes' devices take the host's address as it is.
 */
static int usbnet_set_mac_address(struct net_device *netdev, void *pointer)
{
    struct usbnet         *u       = netdev_priv(netdev);
    const struct sockaddr *address = pointer;
    const u8              *mac     = (const u8 *)address->sa_data;

    if(!is_valid_ether_addr(mac)) return -EINVAL;

    if(u->chip)
    {
        if(!u->chip->set_address)
        {
            dev_warn(&u->dev, "the chip's address cannot be changed: it keeps its own");
            return -EOPNOTSUPP;
        }

        int error = u->chip->set_address(u, mac);

        if(error)
        {
            dev_warn(&u->dev, "the chip does not take the address: it keeps its own");
            return error;
        }
    }

    eth_hw_addr_set(netdev, mac);
    return 0;
}

static const struct net_device_ops usbnet_ops = {
    .ndo_open            = usbnet_open,
    .ndo_stop            = usbnet_stop,
    .ndo_start_xmit      = usbnet_xmit,
    .ndo_set_rx_mode     = usbnet_set_rx_mode,
    .ndo_set_mac_address = usbnet_set_mac_address,
};

static struct usbnet *find(dos64_usb_device *usb)
{
    for(int i = 0; i < DEVICES_MAX; i++)
        if(devices[i] && devices[i]->usb == usb) return devices[i];

    return NULL;
}

static bool is_apple(const dos64_usb_interface *i)
{ return i->interface_class == 0xFF && i->subclass == 0xFD && i->protocol == 0x01; }

static bool is_apple_management(const dos64_usb_interface *i)
{ return i->interface_class == 0xFF && i->subclass == 0xFE && i->protocol == 0x02; }

static bool is_ecm(const dos64_usb_interface *i)
{ return i->interface_class == 0x02 && i->subclass == 0x06 && i->protocol == 0x00; }

/** The vendor's chip of this module that takes @p i, the interface its entry names (0 for most) of its device. */
static const struct usbnet_match *find_chip(const dos64_usb_interface *i)
{
    // Some of them give a CDC configuration as well: there, USBNET.SYS takes the device.
    if(!usbnet_module.chips || i->interface_class == 0x02 || i->interface_class == 0x0A) return NULL;

    for(const struct usbnet_match *m = usbnet_module.chips; m->chip; m++)
        if(m->vendor == i->vendor && m->product == i->product && USBNET_INTERFACE_OF(m->flags) == i->number) return m;

    return NULL;
}

static bool is_ncm(const dos64_usb_interface *i)
{ return i->interface_class == 0x02 && i->subclass == 0x0D && i->protocol == 0x00; }

static bool is_rndis(const dos64_usb_interface *i)
{
    return (i->interface_class == 0x02 && i->subclass == 0x02 && i->protocol == 0xFF) ||
           (i->interface_class == 0xE0 && i->subclass == 0x01 && i->protocol == 0x03) ||
           (i->interface_class == 0xEF && i->subclass == 0x04 && i->protocol == 0x01);
}

/**
 * The bulk endpoints of interface @p number's alternate setting @p alternate, from the configuration descriptor; the
 * Ethernet functional descriptor's address string goes to @p mac_string when it is there.
 */
static void parse_config(const dos64_usb_interface *i, u8 number, u8 alternate, dos64_usb_endpoint *in,
                         dos64_usb_endpoint *out, u8 *mac_string, u8 *ncm_capabilities)
{
    int interface = -1, setting = -1;

    for(unsigned at = 0; at + 2 <= i->config_length && i->config[at] >= 2;)
    {
        const u8 *d = i->config + at;

        if(at + d[0] > i->config_length) break;

        if(d[1] == 4 && d[0] >= 9)
        {
            interface = d[2];
            setting   = d[3];
        }
        else if(d[1] == 5 && d[0] >= 7 && interface == number && setting == alternate && (d[3] & 3) == 2)
        {
            dos64_usb_endpoint e = {d[2], 2, (u16)(d[4] | d[5] << 8), d[6]};

            if(d[2] & 0x80)
                *in = e;
            else
                *out = e;
        }
        else if(d[1] == 0x24 && d[0] >= 13 && d[2] == 0x0F && interface == number && mac_string)
            *mac_string = d[3];
        else if(d[1] == 0x24 && d[0] >= 6 && d[2] == 0x1A && interface == number && ncm_capabilities)
            *ncm_capabilities = d[5];

        at += d[0];
    }
}

/** Reads the address a CDC-ECM device gives as a string of twelve hexadecimal digits. */
static bool ecm_mac(struct usbnet *u, u8 *mac)
{
    u8 string[64];

    if(!u->mac_string) return false;

    int got = dos64k_usb_control(u->usb, 0x80, 0x06, (u16)(3 << 8 | u->mac_string), 0x0409, string, sizeof(string));

    if(got < 2 + 24) return false;

    for(int i = 0; i < 12; i++)
    {
        u8 c = string[2 + 2 * i], v;

        if(c >= '0' && c <= '9')
            v = (u8)(c - '0');
        else if((c | 0x20) >= 'a' && (c | 0x20) <= 'f')
            v = (u8)((c | 0x20) - 'a' + 10);
        else
            return false;

        mac[i / 2] = (u8)(i & 1 ? mac[i / 2] | v : v << 4);
    }

    return true;
}

/** Asks an iPhone whether Personal Hotspot is on: the link is up while it is. */
static void check_apple_carrier(struct usbnet *u)
{
    u8   reply[64];
    int  got = dos64k_usb_control(u->usb, 0xC0, APPLE_CARRIER_CHECK, 0, u->control_interface, reply, sizeof(reply));
    bool on  = (got == 1 && reply[0] == APPLE_CARRIER_ON) || (got >= 2 && reply[1] == APPLE_CARRIER_ON);
    int  raw = got < 0 ? -1 : got == 1 ? reply[0] : got >= 2 ? reply[0] << 8 | reply[1] : 0;

    if(raw != u->carrier_reply)
    {
        dev_info(&u->dev, "Personal Hotspot %s (the iPhone answers %d bytes: %04x)", on ? "on" : "off", got,
                 (unsigned)(raw < 0 ? 0 : raw));
        u->carrier_reply = raw;
    }

    if(on && !netif_carrier_ok(u->netdev))
        netif_carrier_on(u->netdev);
    else if(!on && netif_carrier_ok(u->netdev))
        netif_carrier_off(u->netdev);
}

/** Asks an iPhone whether Personal Hotspot is on, or a vendor's chip whether its link is up. */
static void check_link(struct usbnet *u)
{
    if(!u->chip)
    {
        check_apple_carrier(u);
        return;
    }

    bool on = u->chip->link(u);

    if(on && !netif_carrier_ok(u->netdev))
        netif_carrier_on(u->netdev);
    else if(!on && netif_carrier_ok(u->netdev))
        netif_carrier_off(u->netdev);
}

static void carrier_tick(struct timer_list *timer)
{
    struct usbnet *u = from_timer(u, timer, carrier_timer);

    if(!u->up) return;

    check_link(u);
    mod_timer(&u->carrier_timer, jiffies + HZ);
}

/**
 * Reads an NCM device's NTB parameters and tells it the largest block it may send, while its data interface @p data
 * is in alternate setting 0: 0, or a negative error.
 */
static int ncm_setup(struct usbnet *u, u8 data)
{
    u8 p[28];

    dos64k_usb_control(u->usb, 0x01, 0x0B, 0, data, NULL, 0);

    if(dos64k_usb_control(u->usb, REQUEST_IN_INTERFACE, GET_NTB_PARAMETERS, 0, u->control_interface, p, sizeof(p)) <
       (int)sizeof(p))
    {
        dev_err(&u->dev, "the device gives no NTB parameters");
        return -EIO;
    }

    u16 formats = get16(p + 2);
    u32 in_max  = get32(p + 4);

    u->ncm_out_max       = get32(p + 16);
    u->ncm_out_divisor   = get16(p + 20);
    u->ncm_out_remainder = get16(p + 22);
    u->ncm_out_alignment = get16(p + 24);

    if(!(formats & 1))
    {
        dev_err(&u->dev, "the device has no 16-bit transfer blocks");
        return -EIO;
    }

    // 16-bit blocks are the default; a device that also has 32-bit ones is told.
    if(formats & 2) dos64k_usb_control(u->usb, REQUEST_OUT_INTERFACE, SET_NTB_FORMAT, 0, u->control_interface, NULL, 0);

    // The blocks it sends must fit a receive slot. Capability bit 5 means the request carries a datagram count too.
    u8 size[8] = {0};

    put32(size, in_max && in_max < TRANSFER ? in_max : TRANSFER);

    if(dos64k_usb_control(u->usb, REQUEST_OUT_INTERFACE, SET_NTB_INPUT_SIZE, 0, u->control_interface, size,
                          u->ncm_capabilities & 0x20 ? 8 : 4) < 0)
        dev_warn(&u->dev, "the device does not take the largest block it may send");

    dev_info(&u->dev, "NTB: blocks in up to %u bytes (asked %u), out up to %u, frames out at %u + %u, tables at %u",
             (unsigned)in_max, (unsigned)get32(size), (unsigned)u->ncm_out_max, u->ncm_out_divisor,
             u->ncm_out_remainder, u->ncm_out_alignment);
    return 0;
}

/** Brings the device up once its data interface is there: the address, the filter, and the listening. */
static bool start(struct usbnet *u, const dos64_usb_interface *data)
{
    dos64_usb_endpoint        bulk_in = {0}, bulk_out = {0};
    const dos64_usb_endpoint *in = NULL, *out = NULL;

    if(u->ncm && ncm_setup(u, data->number)) return false;

    if(u->ecm || u->ncm || u->apple)
    {
        // The endpoints are in the data interface's alternate setting 1, which is selected.
        parse_config(data, data->number, 1, &bulk_in, &bulk_out, NULL, NULL);

        if(bulk_in.address && bulk_out.address && dos64k_usb_control(u->usb, 0x01, 0x0B, 1, data->number, NULL, 0) >= 0)
        {
            in  = &bulk_in;
            out = &bulk_out;
        }
    }
    else
        for(unsigned e = 0; e < data->endpoint_count; e++)
            if(data->endpoints[e].type == 2)
            {
                if(data->endpoints[e].address & 0x80)
                    in = &data->endpoints[e];
                else
                    out = &data->endpoints[e];
            }

    if(in && out)
        dev_info(&u->dev, "interface %u%s: bulk IN %02x (%u bytes), bulk OUT %02x (%u bytes)", data->number,
                 u->ecm || u->ncm || u->apple ? ", alternate setting 1" : "", in->address, in->max_packet, out->address,
                 out->max_packet);

    if(!in || !out || !dos64k_usb_configure_endpoint(u->usb, in) || !dos64k_usb_configure_endpoint(u->usb, out))
    {
        dev_err(&u->dev, "no bulk endpoints to use");
        return false;
    }

    u->in             = in->address;
    u->out            = out->address;
    u->in_max_packet  = in->max_packet;
    u->out_max_packet = out->max_packet;

    const u8 *info;
    u8        mac[ETH_ALEN] = {0};
    int       length;

    if(u->chip)
    {
        if(u->chip->init(u, mac)) return false;
    }
    else if(u->apple)
    {
        u8 reply[64];

        if(dos64k_usb_control(u->usb, 0xC0, APPLE_GET_MAC, 0, u->control_interface, reply, sizeof(reply)) >= ETH_ALEN)
            memcpy(mac, reply, ETH_ALEN);
        else
            dev_warn(&u->dev, "the iPhone gives no address: a random address is used");
    }
    else if(u->ecm || u->ncm)
    {
        if(!ecm_mac(u, mac)) dev_warn(&u->dev, "no address string: a random address is used");
    }
    else if(rndis_initialize(u) || (length = rndis_query(u, OID_802_3_PERMANENT_ADDRESS, &info)) != ETH_ALEN)
    {
        dev_err(&u->dev, "the device does not answer RNDIS");
        return false;
    }
    else
        memcpy(mac, info, ETH_ALEN);

    if(is_valid_ether_addr(mac))
        eth_hw_addr_set(u->netdev, mac);
    else
        eth_hw_addr_random(u->netdev);

    if(!u->apple && !u->chip &&
       (u->ecm || u->ncm ? ecm_set_filter(u) : rndis_set32(u, OID_GEN_CURRENT_PACKET_FILTER, packet_filter(u))))
    {
        dev_err(&u->dev, "the device takes no packet filter");
        return false;
    }

    u->up = true;

    struct usbnet **slot = NULL;

    for(int i = 0; i < DEVICES_MAX; i++)
        if(devices[i] == u) slot = &devices[i];

    if(!slot || !dos64k_usb_listen(u->usb, u->in, (u16)u->rx_size, received, slot))
    {
        dev_err(&u->dev, "its bulk IN endpoint cannot be listened to");
        u->up = false;
        return false;
    }

    // A chip that tells its link on its interrupt IN endpoint has it listened to as well; without it, link() asks.
    if(u->chip && u->chip->status)
    {
        const dos64_usb_endpoint *status = NULL;

        for(unsigned e = 0; e < data->endpoint_count; e++)
            if(data->endpoints[e].type == 3 && (data->endpoints[e].address & 0x80)) status = &data->endpoints[e];

        if(!status || !dos64k_usb_configure_endpoint(u->usb, status) ||
           !dos64k_usb_listen(u->usb, status->address, u->chip->status_length, status_received, slot))
            dev_warn(&u->dev, "its interrupt endpoint cannot be listened to: the link is asked for each second");
        else
            dev_info(&u->dev, "interrupt IN %02x (%u bytes) tells the link", status->address, status->max_packet);
    }

    if(register_netdev(u->netdev) < 0)
    {
        u->up = false;
        return false;
    }

    // The link, as the device knows it; up when it does not say.
    u32 connected = 0;

    if(u->apple || u->chip)
    {
        // Personal Hotspot, or the chip's link, is asked about now, then each second.
        check_link(u);
        mod_timer(&u->carrier_timer, jiffies + HZ);
        return true;
    }

    if(!u->ecm && !u->ncm && rndis_query(u, OID_GEN_MEDIA_CONNECT_STATUS, &info) == 4) connected = get32(info);

    if(connected == 0)
        netif_carrier_on(u->netdev);
    else
        netif_carrier_off(u->netdev);

    return true;
}

/** Frees a device's memory, from deferred work queued after any poll that was queued for it. */
static void free_later(void *argument)
{
    struct net_device *netdev = argument;
    struct usbnet     *u      = netdev_priv(netdev);

    kfree(u->rx);
    free_netdev(netdev);
}

/** Takes a device out of the table, so that its listening endpoint no longer reaches it, and frees it later. */
static void forget(struct usbnet *u)
{
    unsigned long flags;

    local_irq_save(flags);

    for(int i = 0; i < DEVICES_MAX; i++)
        if(devices[i] == u) devices[i] = NULL;

    u->up = false;
    local_irq_restore(flags);

    napi_disable(&u->napi);

    if(u->apple || u->chip) del_timer(&u->carrier_timer);

    if(!dos64k_defer(free_later, u->netdev))
        dos64k_log("usbnet: %s's memory is left, as no work could be queued", u->name);
}

static bool usbnet_probe(void *context, dos64_usb_device *usb, const dos64_usb_interface *interface)
{
    (void)context;

    // An iPhone's management interface, which comes before its Ethernet interface: usbmux, in IPHETH.SYS.
    if(usbnet_module.management_probe && is_apple_management(interface))
        return usbnet_module.management_probe(usb, interface);

    struct usbnet *u = find(usb);

    // The data interface of a device whose control interface was taken: it starts the device.
    if(u)
    {
        if(interface->interface_class != 0x0A || u->up) return false;

        if(!start(u, interface))
        {
            forget(u);
            return false;
        }

        return true;
    }

    const struct usbnet_match *match = find_chip(interface);

    bool class = usbnet_module.classes && (is_rndis(interface) || is_ecm(interface) || is_ncm(interface));

    if(!match && !class && !(usbnet_module.apple && is_apple(interface))) return false;

    int slot = -1;

    for(int i = 0; i < DEVICES_MAX && slot < 0; i++)
        if(!devices[i]) slot = i;

    if(slot < 0) return false;

    struct net_device *netdev = alloc_etherdev(sizeof(struct usbnet));

    if(!netdev) return false;

    u                    = netdev_priv(netdev);
    u->netdev            = netdev;
    u->usb               = usb;
    u->control_interface = interface->number;
    u->ecm               = !match && usbnet_module.classes && is_ecm(interface);
    u->ncm               = !match && usbnet_module.classes && is_ncm(interface);
    u->apple             = !match && usbnet_module.apple && is_apple(interface);
    u->chip              = match ? match->chip : NULL;
    u->chip_flags        = match ? match->flags & ~USBNET_INTERFACE(0xFF) : 0;
    u->rx_size           = match ? match->chip->rx_size : u->apple ? APPLE_TRANSFER : TRANSFER;
    u->rx                = kzalloc((size_t)RX_SLOTS * u->rx_size, GFP_KERNEL);

    if(!u->rx)
    {
        free_netdev(netdev);
        return false;
    }

    if(u->ecm || u->ncm)
    {
        dos64_usb_endpoint unused_in = {0}, unused_out = {0};

        parse_config(interface, interface->number, 0, &unused_in, &unused_out, &u->mac_string, &u->ncm_capabilities);
    }

    strscpy(u->name, interface->name, sizeof(u->name));
    u->dev.name = u->name;
    u->dev.usb  = u->name;
    SET_NETDEV_DEV(netdev, &u->dev);
    netdev->netdev_ops = &usbnet_ops;
    netdev->dos64_card = match      ? match->card
                         : u->apple ? "iPhone USB tethering"
                         : u->ecm   ? "USB CDC-ECM network device"
                         : u->ncm   ? "USB CDC-NCM network device"
                                    : "USB RNDIS network device";
    netif_napi_add(netdev, &u->napi, usbnet_poll);
    netif_carrier_off(netdev);
    u->carrier_reply = -2;
    timer_setup(&u->carrier_timer, carrier_tick, 0);
    devices[slot] = u;

    // An iPhone's interface, and a vendor's chip's, carries both control and data: it starts now.
    if((u->apple || u->chip) && !start(u, interface))
    {
        forget(u);
        return false;
    }

    return true;
}

static void usbnet_disconnect(void *context, dos64_usb_device *usb)
{
    (void)context;

    if(usbnet_module.management_disconnect) usbnet_module.management_disconnect(usb);

    struct usbnet *u = find(usb);

    if(!u) return;

    bool registered = u->up;

    forget(u);

    if(registered)
    {
        netif_carrier_off(u->netdev);
        unregister_netdev(u->netdev);
    }

    dev_info(&u->dev, "unplugged: %s is gone", u->netdev->name);
}

static const dos64_usb_driver usbnet_driver = {
    .name       = dos64_link_name,
    .probe      = usbnet_probe,
    .disconnect = usbnet_disconnect,
};

/** Registers with the USB core and stays loaded: devices are taken as they are plugged in, now or later. */
int DriverEntry(const dos64_driver_info *info)
{
    // ABI 6 brought USB devices; a module may need a later one.
    u32 abi = usbnet_module.abi > 6 ? usbnet_module.abi : 6;

    if(info->abi < abi)
    {
        dos64k_print("%s.SYS: needs a DOS64 kernel of driver ABI %u or later; this one is of ABI %u", dos64_link_name,
                     abi, info->abi);
        return -DOS64_E_NOT_SUPPORTED;
    }

    if(!dos64_parse_arguments(info->arguments, NULL)) return -DOS64_E_INVALID_PARAMETER;

    if(usbnet_module.load && !usbnet_module.load())
    {
        dos64k_print("%s.SYS: its device cannot be added", dos64_link_name);
        return -DOS64_E_NOT_READY;
    }

    int r = dos64k_usb_register(&usbnet_driver);

    if(r < 0) return r;

    if(!dos64_quiet) dos64k_print("%s.SYS: waiting for %s", dos64_link_name, usbnet_module.waiting);

    return 0;
}