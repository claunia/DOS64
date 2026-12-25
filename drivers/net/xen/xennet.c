// SPDX-License-Identifier: ISC
/*
 * This file is part of DOS64.
 * Copyright (c) 2015, 2016 Mike Belopuhov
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
 * @file xennet.c
 * @brief XENNET.SYS: Xen's paravirtual network device (netfront), for DOS64 as a Xen HVM guest.
 *
 * Ported from OpenBSD's xnf(4) (if_xnf.c 1.70, ISC license, by Mike Belopuhov) to DOS64's Linux driver interface
 * (D128), with xen.c for hypercalls, grant references and the XenStore. Linux's xen-netfront is GPL-2.0-only, so it
 * is not ported.
 *
 * Each vif under device/vif in the XenStore becomes an interface: its TX and RX rings, one page each, and a page for
 * each of its 128 receive and 128 transmit buffers are granted to the backend's domain once, and an unbound event
 * channel is made for the backend to bind. Once the backend waits (InitWait), the rings, the channel and the features
 * go in the vif's node, which is then Connected, and the link is up once the backend is Connected too. The backend
 * copies each received frame into a buffer (request-rx-copy); each frame sent is copied into a buffer, one request
 * apiece. Xen's events come by interrupt, on a vector of the driver's own (xen.c): the backend's schedules the poll,
 * and the rings' event indexes say when each side wants to be told.
 *
 * Left out: scatter-gather and frames split over several buffers (they are dropped), checksum offloads (the backend is
 * told feature-no-csum-offload), multicast control, split event channels, several queues, suspend and resume, and
 * unloading.
 */

#define DRV_NAME        "xennet"
#define DOS64_LINK_NAME "XENNET"

#include <linux/etherdevice.h>
#include <linux/module.h>
#include <linux/netdevice.h>

#include "xen.h"

/** Xen finds itself by CPUID; its HVM guests show the Xen platform PCI device, which INSTALLHW looks for (D175). */
static const dos64_pci_match xen_platform[] = {
    {0x5853, 0x0001, DOS64_HWIDS_ANY, DOS64_HWIDS_ANY, 0, 0}
};

DOS64_DRIVER_HWIDS(DOS64_HWIDS_PCI, xen_platform);

#define RX_BUFFERS 128  ///< Fewer than the ring's 256 slots: a reposted request never meets an unread response.
#define TX_BUFFERS 128
#define VIF_MAX    4
#define PAGE       4096

/// How long the backend has to reach each state, in milliseconds.
#define BACKEND_TIMEOUT 5000

struct xennet
{
    struct net_device     *netdev;
    struct napi_struct     napi;
    struct device          dev;
    char                   node[32];  ///< The vif's XenStore path, "device/vif/0".
    char                   backend[128];
    domid_t                domid;
    evtchn_port_t          port;
    struct netif_tx_sring *tx;
    struct netif_rx_sring *rx;
    uint32_t               tx_cons, rx_cons;  ///< The next response to read.
    uint32_t               tx_prod, rx_prod;  ///< The next request to write.
    u8                    *rx_buffer[RX_BUFFERS];
    grant_ref_t            rx_ref[RX_BUFFERS];
    u8                    *tx_buffer[TX_BUFFERS];
    grant_ref_t            tx_ref[TX_BUFFERS];
    u16                    tx_free[TX_BUFFERS];  ///< The buffers not being sent, a stack.
    unsigned               tx_free_count;
    unsigned               tx_length[TX_BUFFERS];
    bool                   rx_dropping;  ///< The frame being received is split over buffers, so it is dropped.
};

/** Gives the backend the requests from @p old to @p prod, and signals it if it waits for them, as Xen's rings do. */
static void push_requests(struct xennet *x, volatile uint32_t *req_prod, volatile uint32_t *req_event, uint32_t prod)
{
    uint32_t old = *req_prod;

    wmb();
    *req_prod = prod;
    mb();

    if(prod - *req_event < prod - old) xen_evtchn_send(x->port);
}

static void post_rx(struct xennet *x, u16 id)
{
    struct netif_rx_request *req = &x->rx->ring[x->rx_prod++ & (NETIF_RING_SIZE - 1)].req;

    req->id   = id;
    req->gref = x->rx_ref[id];
}

/** Takes the backend's answers to frames sent, and gives their buffers back. */
static void reclaim_tx(struct xennet *x)
{
    uint32_t prod  = READ_ONCE(x->tx->rsp_prod);
    bool     freed = false;

    rmb();

    for(; x->tx_cons != prod; x->tx_cons++)
    {
        struct netif_tx_response *rsp = &x->tx->ring[x->tx_cons & (NETIF_RING_SIZE - 1)].rsp;

        if(rsp->status == NETIF_RSP_NULL || rsp->id >= TX_BUFFERS) continue;

        if(rsp->status == NETIF_RSP_OKAY)
        {
            x->netdev->stats.tx_packets++;
            x->netdev->stats.tx_bytes += x->tx_length[rsp->id];
        }
        else
            x->netdev->stats.tx_errors++;

        x->tx_free[x->tx_free_count++] = rsp->id;
        freed                          = true;
    }

    x->tx->rsp_event = x->tx_cons + 1;
    mb();

    if(freed && netif_queue_stopped(x->netdev)) netif_wake_queue(x->netdev);
}

static int xennet_poll(struct napi_struct *napi, int budget)
{
    struct xennet *x    = container_of(napi, struct xennet, napi);
    int            done = 0;
    uint32_t       prod = READ_ONCE(x->rx->rsp_prod);

    reclaim_tx(x);
    rmb();

    while(done < budget && x->rx_cons != prod)
    {
        struct netif_rx_response rsp = x->rx->ring[x->rx_cons++ & (NETIF_RING_SIZE - 1)].rsp;

        if(rsp.id >= RX_BUFFERS)
        {
            x->netdev->stats.rx_errors++;
            continue;
        }

        done++;

        bool more = rsp.flags & NETRXF_more_data;

        if(x->rx_dropping || more || rsp.status <= 0 || rsp.offset + rsp.status > PAGE)
        {
            // A broken response, or a frame over several buffers: the whole frame is dropped.
            if(!x->rx_dropping) x->netdev->stats.rx_errors++;

            x->rx_dropping = more;
            post_rx(x, rsp.id);
            continue;
        }

        unsigned        length = (unsigned)rsp.status;
        struct sk_buff *skb    = netdev_alloc_skb_ip_align(x->netdev, length);

        if(skb)
        {
            memcpy(skb_put(skb, length), x->rx_buffer[rsp.id] + rsp.offset, length);
            skb->protocol = eth_type_trans(skb, x->netdev);
            x->netdev->stats.rx_packets++;
            x->netdev->stats.rx_bytes += length;
            napi_gro_receive(napi, skb);
        }
        else
            x->netdev->stats.rx_dropped++;

        post_rx(x, rsp.id);
    }

    x->rx->rsp_event = x->rx_cons + 1;
    push_requests(x, &x->rx->req_prod, &x->rx->req_event, x->rx_prod);

    // A response that came after the rings were read, before their event indexes moved, has no event of its own.
    if(done < budget)
    {
        napi_complete_done(napi, done);
        mb();

        if(READ_ONCE(x->rx->rsp_prod) != x->rx_cons || READ_ONCE(x->tx->rsp_prod) != x->tx_cons) napi_schedule(napi);
    }

    return done;
}

/** The backend's event, in the interrupt: it answered on a ring. */
static void xennet_event(void *context)
{
    struct xennet *x = context;

    napi_schedule(&x->napi);
}

static netdev_tx_t xennet_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct xennet *x = netdev_priv(netdev);

    if(skb->len > ETH_FRAME_LEN)
    {
        netdev->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }

    if(!x->tx_free_count) reclaim_tx(x);

    if(!x->tx_free_count)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    u16      id     = x->tx_free[--x->tx_free_count];
    unsigned length = skb->len < ETH_ZLEN ? ETH_ZLEN : skb->len;

    memcpy(x->tx_buffer[id], skb->data, skb->len);

    if(length > skb->len) memset(x->tx_buffer[id] + skb->len, 0, length - skb->len);

    dev_consume_skb_any(skb);

    struct netif_tx_request *req = &x->tx->ring[x->tx_prod++ & (NETIF_RING_SIZE - 1)].req;

    req->gref        = x->tx_ref[id];
    req->offset      = 0;
    req->flags       = 0;
    req->id          = id;
    req->size        = (u16)length;
    x->tx_length[id] = length;
    push_requests(x, &x->tx->req_prod, &x->tx->req_event, x->tx_prod);
    return NETDEV_TX_OK;
}

static int xennet_open(struct net_device *netdev)
{
    struct xennet *x = netdev_priv(netdev);

    napi_enable(&x->napi);
    netif_start_queue(netdev);
    netif_carrier_on(netdev);  // The backend is Connected: the vif's link is up.
    return 0;
}

static int xennet_stop(struct net_device *netdev)
{
    struct xennet *x = netdev_priv(netdev);

    netif_stop_queue(netdev);
    napi_disable(&x->napi);
    netif_carrier_off(netdev);
    return 0;
}

static const struct net_device_ops xennet_ops = {
    .ndo_open       = xennet_open,
    .ndo_stop       = xennet_stop,
    .ndo_start_xmit = xennet_xmit,
};

static int nibble(char c)
{
    if(c >= '0' && c <= '9') return c - '0';

    if((c | 0x20) >= 'a' && (c | 0x20) <= 'f') return (c | 0x20) - 'a' + 10;

    return -1;
}

/** Parses "00:16:3e:01:02:03": false when it is not an address. */
static bool parse_mac(const char *text, u8 mac[ETH_ALEN])
{
    for(int i = 0; i < ETH_ALEN; i++, text += 3)
    {
        int hi = nibble(text[0]), lo = nibble(text[1]);

        if(hi < 0 || lo < 0 || (i < ETH_ALEN - 1 && text[2] != ':')) return false;

        mac[i] = (u8)(hi << 4 | lo);
    }

    return true;
}

/** Reads a property of @p node into @p value. */
static bool read_property(const char *node, const char *name, char *value, size_t size)
{
    char path[192];

    dos64k_format(path, sizeof(path), "%s/%s", node, name);
    return xs_read(path, value, size);
}

static bool write_property(struct xennet *x, const char *name, uint64_t value)
{
    char path[64];

    dos64k_format(path, sizeof(path), "%s/%s", x->node, name);

    if(xs_write_number(path, value)) return true;

    dev_err(&x->dev, "cannot write %s", path);
    return false;
}

/** A page of DMA memory granted to the backend: NULL when there is none, or no grant reference is left. */
static void *granted_page(struct xennet *x, bool readonly, grant_ref_t *ref)
{
    dma_addr_t physical;
    void      *page = dma_alloc_coherent(&x->dev, PAGE, &physical, GFP_KERNEL);

    if(!page) return NULL;

    int64_t r = xen_grant(physical, x->domid, readonly);

    // The page is kept even when it cannot be granted: the driver is unloaded then, and a granted page must not go
    // back to the kernel.
    if(r < 0) return NULL;

    *ref = (grant_ref_t)r;
    return page;
}

/** Sets up the rings and buffers, then connects to the backend as XenBus asks: false when it does not answer. */
static bool connect(struct xennet *x)
{
    grant_ref_t tx_ring_ref, rx_ring_ref;

    if(!(x->tx = granted_page(x, false, &tx_ring_ref)) || !(x->rx = granted_page(x, false, &rx_ring_ref)))
    {
        dev_err(&x->dev, "no memory or grant references for the rings");
        return false;
    }

    x->tx->req_event = x->tx->rsp_event = 1;
    x->rx->req_event = x->rx->rsp_event = 1;

    for(u16 i = 0; i < RX_BUFFERS; i++)
        if(!(x->rx_buffer[i] = granted_page(x, false, &x->rx_ref[i])))
        {
            dev_err(&x->dev, "no memory or grant references for the receive buffers");
            return false;
        }

    for(u16 i = 0; i < TX_BUFFERS; i++)
    {
        if(!(x->tx_buffer[i] = granted_page(x, true, &x->tx_ref[i])))
        {
            dev_err(&x->dev, "no memory or grant references for the transmit buffers");
            return false;
        }

        x->tx_free[x->tx_free_count++] = (u16)(TX_BUFFERS - 1 - i);
    }

    // Every receive buffer is the backend's from the start.
    for(u16 i = 0; i < RX_BUFFERS; i++) post_rx(x, i);

    wmb();
    x->rx->req_prod = x->rx_prod;

    int64_t port = xen_evtchn_alloc_unbound(x->domid);

    if(port < 0)
    {
        dev_err(&x->dev, "no event channel to domain %u", x->domid);
        return false;
    }

    x->port = (evtchn_port_t)port;

    char path[160];

    dos64k_format(path, sizeof(path), "%s/state", x->backend);

    int state = xs_wait_state(path, 1u << XenbusStateInitWait | 1u << XenbusStateConnected, BACKEND_TIMEOUT);

    if(state != XenbusStateInitWait && state != XenbusStateConnected)
    {
        dev_err(&x->dev, "the backend %s is in state %d, not waiting for its frontend", x->backend, state);
        return false;
    }

    if(!write_property(x, "tx-ring-ref", tx_ring_ref) || !write_property(x, "rx-ring-ref", rx_ring_ref) ||
       !write_property(x, "event-channel", x->port) || !write_property(x, "request-rx-copy", 1) ||
       !write_property(x, "feature-rx-notify", 1) || !write_property(x, "feature-no-csum-offload", 1) ||
       !write_property(x, "state", XenbusStateConnected))
        return false;

    if((state = xs_wait_state(path, 1u << XenbusStateConnected, BACKEND_TIMEOUT)) != XenbusStateConnected)
    {
        dev_err(&x->dev, "the backend %s is in state %d, not Connected", x->backend, state);
        return false;
    }

    return true;
}

/** Brings up the vif at @p node, "device/vif/0": false when it cannot. */
static bool attach(const char *node)
{
    char     text[128];
    uint64_t domid;

    if(!read_property(node, "backend", text, sizeof(text)) || !text[0])
    {
        dos64k_log(DRV_NAME ": %s has no backend", node);
        return false;
    }

    char path[64];

    dos64k_format(path, sizeof(path), "%s/backend-id", node);

    if(!xs_read_number(path, &domid) || domid > 0xFFFF) domid = 0;

    struct net_device *netdev = alloc_etherdev(sizeof(struct xennet));

    if(!netdev) return false;

    struct xennet *x = netdev_priv(netdev);

    x->netdev = netdev;
    x->domid  = (domid_t)domid;
    strscpy(x->node, node, sizeof(x->node));
    strscpy(x->backend, text, sizeof(x->backend));
    x->dev.name = x->node;
    x->dev.xen  = x->node;
    SET_NETDEV_DEV(netdev, &x->dev);

    // The frontend's node has the address on Xen, the backend's on QEMU.
    u8 mac[ETH_ALEN];

    if((read_property(x->node, "mac", text, sizeof(text)) || read_property(x->backend, "mac", text, sizeof(text))) &&
       parse_mac(text, mac) && is_valid_ether_addr(mac))
        eth_hw_addr_set(netdev, mac);
    else
    {
        dev_warn(&x->dev, "no address in the XenStore: a random one");
        eth_hw_addr_random(netdev);
    }

    dev_info(&x->dev, "backend %s, domain %u", x->backend, x->domid);

    // What is set up stays when connecting fails: the backend may still hold grants to it.
    if(!connect(x)) return false;

    netdev->netdev_ops = &xennet_ops;
    netdev->dos64_card = "Xen network device";
    netif_napi_add(netdev, &x->napi, xennet_poll);
    netif_carrier_off(netdev);

    if(!xen_evtchn_bind(x->port, xennet_event, x))
    {
        dev_err(&x->dev, "no room for its event channel");
        return false;
    }

    if(register_netdev(netdev) < 0) return false;

    dev_info(&x->dev, "card %s, event channel %u", netdev->name, x->port);
    return true;
}

const char dos64_link_name[] = DOS64_LINK_NAME;

/** Finds Xen and its vifs, and brings each one up. */
int DriverEntry(const dos64_driver_info *info)
{
    // ABI 8 brought a vector of the driver's own, which Xen's event channel upcall needs.
    if(info->abi < 8)
    {
        dos64k_print("XENNET.SYS: needs a DOS64 kernel of driver ABI 8 or later; this one is of ABI %u", info->abi);
        return -DOS64_E_NOT_SUPPORTED;
    }

    if(!dos64_parse_arguments(info->arguments, NULL)) return -DOS64_E_INVALID_PARAMETER;

    if(!xen_init()) return -DOS64_E_FILE_NOT_FOUND;

    char list[256];
    int  count = xs_directory("device/vif", list, sizeof(list));

    if(count <= 0)
    {
        dos64k_log(DRV_NAME ": Xen has no network device (device/vif is empty)");
        return -DOS64_E_FILE_NOT_FOUND;
    }

    // The vifs another copy of the driver has connected are left alone, and with none free the grant table, which
    // that copy uses, is not touched.
    char        nodes[VIF_MAX][32];
    int         free  = 0;
    const char *entry = list;

    for(int i = 0; i < count && free < VIF_MAX; i++, entry += strlen(entry) + 1)
    {
        char     path[64];
        uint64_t state;

        dos64k_format(nodes[free], sizeof(nodes[free]), "device/vif/%s", entry);
        dos64k_format(path, sizeof(path), "%s/state", nodes[free]);

        if(xs_read_number(path, &state) && state == XenbusStateConnected)
            dos64k_log(DRV_NAME ": %s is connected already", nodes[free]);
        else
            free++;
    }

    if(free == 0 || !xen_grant_table_init() || !xen_events_init())
    {
        dos64k_log(DRV_NAME ": no card found");
        return -DOS64_E_FILE_NOT_FOUND;
    }

    int cards = 0;

    for(int i = 0; i < free; i++)
        if(attach(nodes[i])) cards++;

    if(cards <= 0) dos64k_log(DRV_NAME ": no card found");

    return cards > 0 ? 0 : -DOS64_E_FILE_NOT_FOUND;
}