// SPDX-License-Identifier: MIT
/*
 * This file is part of DOS64.
 * Copyright (c) 2004, 2005, 2006, 2007, Keir Fraser <keir@xensource.com>
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to
 * deal in the Software without restriction, including without limitation the
 * rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
 * sell copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */
/**
 * @file xen_public.h
 * @brief The part of Xen's public interface XENNET.SYS uses: hypercalls, HVM parameters, event channels, grant
 * tables, the XenStore ring and the netif rings.
 *
 * Definitions from Xen's public headers (xen/include/public: xen.h, hvm/hvm_op.h, hvm/params.h, event_channel.h,
 * grant_table.h, memory.h, io/xs_wire.h, io/xenbus.h, io/ring.h and io/netif.h), under their MIT license, as OpenBSD's
 * xenreg.h carries them; only what a polled netfront needs, in fixed layouts instead of Xen's ring macros.
 */

#ifndef DOS64_XEN_PUBLIC_H
#define DOS64_XEN_PUBLIC_H

#include <stdint.h>

/// CPUID: the hypervisor's leaves, from 40000000h, every 100h, and what follows the signature's.

#define XEN_CPUID_FIRST     0x40000000u
#define XEN_CPUID_LAST      0x40010000u
#define XEN_CPUID_VERSION   1  ///< EAX: major version << 16 | minor version.
#define XEN_CPUID_HYPERCALL 2  ///< EAX: hypercall pages, EBX: the MSR that installs them.

/// "XenVMMXenVMM" in EBX, ECX and EDX.
#define XEN_SIGNATURE_EBX 0x566E6558u
#define XEN_SIGNATURE_ECX 0x65584D4Du
#define XEN_SIGNATURE_EDX 0x4D4D566Eu

/// Hypercalls, each at its number times 32 in the hypercall page.

#define __HYPERVISOR_memory_op        12
#define __HYPERVISOR_xen_version      17
#define __HYPERVISOR_grant_table_op   20
#define __HYPERVISOR_event_channel_op 32
#define __HYPERVISOR_hvm_op           34

#define DOMID_SELF 0x7FF0u

typedef uint16_t domid_t;
typedef uint32_t evtchn_port_t;
typedef uint32_t grant_ref_t;

/// XENVER_version: the version, major << 16 | minor.
#define XENVER_version 0

/// HVM parameters.

#define HVMOP_set_param        0
#define HVMOP_get_param        1
#define HVM_PARAM_CALLBACK_IRQ 0
#define HVM_PARAM_STORE_PFN    1
#define HVM_PARAM_STORE_EVTCHN 2

/// HVM_PARAM_CALLBACK_IRQ's value for a vector: its type in the top byte, the vector in the low one.
#define HVM_PARAM_CALLBACK_TYPE_VECTOR(vector) (2ULL << 56 | (uint64_t)(vector))

struct xen_hvm_param
{
    domid_t  domid;
    uint32_t index;
    uint64_t value;
};

/// Event channels.

#define EVTCHNOP_close         3
#define EVTCHNOP_send          4
#define EVTCHNOP_alloc_unbound 6
#define EVTCHNOP_unmask        9

struct evtchn_alloc_unbound
{
    domid_t       dom, remote_dom;
    evtchn_port_t port;
};

struct evtchn_send
{ evtchn_port_t port; };

struct evtchn_close
{ evtchn_port_t port; };

struct evtchn_unmask
{ evtchn_port_t port; };

/// The shared info page: 32 vCPUs' vcpu_info of 64 bytes, then the pending and masked event channels' bits.

#define SHARED_VCPU_UPCALL_PENDING 0  ///< A byte of vCPU 0's vcpu_info.
#define SHARED_VCPU_PENDING_SEL    8  ///< Which words of the pending bits have ports pending: 64 bits.
#define SHARED_EVTCHN_PENDING      2048
#define SHARED_EVTCHN_MASK         2560

/// Memory: pages of Xen's put into the guest's physical address space.

#define XENMEM_add_to_physmap   7
#define XENMAPSPACE_shared_info 0
#define XENMAPSPACE_grant_table 1

struct xen_add_to_physmap
{
    domid_t  domid;
    uint16_t size;
    uint32_t space;
    uint64_t idx;
    uint64_t gpfn;
};

/// Grant tables, version 1.

#define GNTTABOP_query_size        6
#define GNTTAB_NR_RESERVED_ENTRIES 8

#define GTF_permit_access 0x0001
#define GTF_readonly      0x0004

struct grant_entry_v1
{
    uint16_t flags;
    domid_t  domid;
    uint32_t frame;
};

struct gnttab_query_size
{
    domid_t  dom;
    uint32_t nr_frames;
    uint32_t max_nr_frames;
    int16_t  status;
};

/// The XenStore: one page with a ring for requests and one for responses, of messages with this header.

#define XS_DIRECTORY   1
#define XS_READ        2
#define XS_WRITE       11
#define XS_WATCH_EVENT 15
#define XS_ERROR       16

#define XENSTORE_RING_SIZE   1024
#define XENSTORE_PAYLOAD_MAX 4096

struct xsd_sockmsg
{
    uint32_t type;
    uint32_t req_id;
    uint32_t tx_id;
    uint32_t len;
};

struct xenstore_domain_interface
{
    char     req[XENSTORE_RING_SIZE];
    char     rsp[XENSTORE_RING_SIZE];
    uint32_t req_cons, req_prod;
    uint32_t rsp_cons, rsp_prod;
};

/// XenBus states, as the state nodes hold them in decimal.

#define XenbusStateInitialising 1
#define XenbusStateInitWait     2
#define XenbusStateInitialised  3
#define XenbusStateConnected    4
#define XenbusStateClosing      5
#define XenbusStateClosed       6

/// netif: a shared ring in one page, its header then 256 slots, each holding a request or its response.

#define NETIF_RING_SIZE 256

#define NETTXF_csum_blank     0x0001
#define NETTXF_data_validated 0x0002
#define NETTXF_more_data      0x0004
#define NETTXF_extra_info     0x0008

#define NETRXF_data_validated 0x0001
#define NETRXF_csum_blank     0x0002
#define NETRXF_more_data      0x0004
#define NETRXF_extra_info     0x0008

#define NETIF_RSP_OKAY 0
#define NETIF_RSP_NULL 1

struct netif_tx_request
{
    grant_ref_t gref;
    uint16_t    offset;
    uint16_t    flags;
    uint16_t    id;
    uint16_t    size;
};

struct netif_tx_response
{
    uint16_t id;
    int16_t  status;
};

struct netif_rx_request
{
    uint16_t    id;
    uint16_t    pad;
    grant_ref_t gref;
};

struct netif_rx_response
{
    uint16_t id;
    uint16_t offset;
    uint16_t flags;
    int16_t  status;
};

struct netif_tx_sring
{
    uint32_t req_prod, req_event;
    uint32_t rsp_prod, rsp_event;
    uint8_t  pad[48];

    union
    {
        struct netif_tx_request  req;
        struct netif_tx_response rsp;
    } ring[NETIF_RING_SIZE];
};

struct netif_rx_sring
{
    uint32_t req_prod, req_event;
    uint32_t rsp_prod, rsp_event;
    uint8_t  pad[48];

    union
    {
        struct netif_rx_request  req;
        struct netif_rx_response rsp;
    } ring[NETIF_RING_SIZE];
};

_Static_assert(sizeof(struct netif_tx_sring) == 64 + 12 * NETIF_RING_SIZE, "the netif TX ring's layout");
_Static_assert(sizeof(struct netif_rx_sring) == 64 + 8 * NETIF_RING_SIZE, "the netif RX ring's layout");
_Static_assert(sizeof(struct xen_add_to_physmap) == 24, "xen_add_to_physmap's layout");
_Static_assert(sizeof(struct gnttab_query_size) == 16, "gnttab_query_size's layout");

#endif