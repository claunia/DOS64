// SPDX-License-Identifier: ISC
/*
 * This file is part of DOS64.
 * Copyright (c) 2015, 2016, 2017 Mike Belopuhov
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
 * @file xen.c
 * @brief XENNET.SYS's Xen layer: hypercalls, event channels, the grant table and a XenStore client.
 *
 * Ported from OpenBSD's xen(4) (xen.c 1.101 and xenstore.c 1.50, ISC license, by Mike Belopuhov) to a DOS64 driver.
 * Xen is found through its CPUID leaves and its hypercall page is installed through the MSR they name, in a page of
 * the driver's own code, which Xen fills in. The grant table's first frame is put at a page of DMA memory; references
 * are handed out one after another and never given back, as the netfront grants its pages once.
 *
 * The XenStore client sends one request at a time and polls its page's response ring for the answer, as xenstore.c
 * does while the system is cold: there is no event channel upcall, so the hypervisor's notifications are not used,
 * and watches and transactions are left out. Also left out: the shared info page, interrupts, suspend and resume,
 * hot-plugging and grant table growth past one frame.
 */

#define DRV_NAME "xennet"

#include <linux/dos64_compat.h>

#include "xen.h"

/// How long the XenStore has to answer, in milliseconds.
#define XS_TIMEOUT 2000

/// The hypercall page: Xen writes a stub for each hypercall in it, 32 bytes apiece, when its MSR is written. It is in
/// the code section, page-aligned, so that it can be run; Xen writes it through its physical address.
__asm__(".text\n"
        ".balign 4096\n"
        ".globl xen_hypercall_page\n"
        "xen_hypercall_page:\n"
        ".fill 4096, 1, 0xC3\n");

extern const uint8_t xen_hypercall_page[4096];

static volatile struct xenstore_domain_interface *store;
static evtchn_port_t                              store_port;
static uint32_t                                   store_request;

static volatile struct grant_entry_v1 *grant_table;
static uint32_t                        grant_next  = GNTTAB_NR_RESERVED_ENTRIES;
static uint32_t                        grant_limit = 0;

/** Calls hypercall @p op with up to three arguments, in RDI, RSI and RDX: Xen's answer, negative on errors. */
static long hypercall(unsigned op, uint64_t a1, uint64_t a2, uint64_t a3)
{
    const uint8_t *entry = xen_hypercall_page + op * 32;
    long           result;

    // The call's return address must not land on the red zone of the function this is inlined in.
    __asm__ volatile("sub $128, %%rsp\n\t"
                     "call *%[entry]\n\t"
                     "add $128, %%rsp"
                     : "=a"(result), "+D"(a1), "+S"(a2), "+d"(a3)
                     : [entry] "r"(entry)
                     : "memory", "cc", "rcx", "r8", "r9", "r10", "r11");
    return result;
}

static void cpuid(uint32_t leaf, uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d)
{ __asm__ volatile("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(leaf), "c"(0)); }

static void wrmsr(uint32_t msr, uint64_t value)
{ __asm__ volatile("wrmsr" : : "c"(msr), "a"((uint32_t)value), "d"((uint32_t)(value >> 32)) : "memory"); }

/** The first of the hypervisor's CPUID leaves that says Xen, or 0. */
static uint32_t find_xen(void)
{
    uint32_t a, b, c, d;

    for(uint32_t base = XEN_CPUID_FIRST; base < XEN_CPUID_LAST; base += 0x100)
    {
        cpuid(base, &a, &b, &c, &d);

        if(b == XEN_SIGNATURE_EBX && c == XEN_SIGNATURE_ECX && d == XEN_SIGNATURE_EDX && a - base >= 2) return base;
    }

    return 0;
}

static bool get_param(uint32_t index, uint64_t *value)
{
    struct xen_hvm_param param = {.domid = DOMID_SELF, .index = index};
    long                 r     = hypercall(__HYPERVISOR_hvm_op, HVMOP_get_param, (uint64_t)&param, 0);

    *value = param.value;
    return r == 0;
}

bool xen_init(void)
{
    uint32_t a, b, c, d;
    uint32_t base = 0;

    // CPUID's hypervisor bit first: without it, the leaves read whatever the processor's last basic leaf holds.
    cpuid(1, &a, &b, &c, &d);

    if(c & (1u << 31)) base = find_xen();

    if(!base)
    {
        dos64k_log(DRV_NAME ": not running on Xen (no Xen CPUID leaves)");
        return false;
    }

    uint32_t version;

    cpuid(base + XEN_CPUID_VERSION, &version, &b, &c, &d);
    cpuid(base + XEN_CPUID_HYPERCALL, &a, &b, &c, &d);

    if(a != 1)
    {
        dos64k_log(DRV_NAME ": Xen asks for %u hypercall pages, not one", a);
        return false;
    }

    uint64_t page = dos64k_physical(xen_hypercall_page);

    if(!page || (page & 0xFFF))
    {
        dos64k_log(DRV_NAME ": the hypercall page is not page-aligned");
        return false;
    }

    wrmsr(b, page);

    long running = hypercall(__HYPERVISOR_xen_version, XENVER_version, 0, 0);

    dos64k_log(DRV_NAME ": Xen %u.%u (CPUID %x), hypercall page at %llx, version call says %ld.%ld", version >> 16,
               version & 0xFFFF, base, (unsigned long long)page, running >> 16, running & 0xFFFF);

    uint64_t pfn, port;

    if(!get_param(HVM_PARAM_STORE_PFN, &pfn) || !get_param(HVM_PARAM_STORE_EVTCHN, &port) || !pfn)
    {
        dos64k_log(DRV_NAME ": Xen gives no XenStore");
        return false;
    }

    store      = dos64k_map_device(pfn << 12, 4096);
    store_port = (evtchn_port_t)port;

    if(!store)
    {
        dos64k_log(DRV_NAME ": the XenStore's page at %llx cannot be mapped", (unsigned long long)(pfn << 12));
        return false;
    }

    dos64k_log(DRV_NAME ": XenStore at %llx, event channel %u", (unsigned long long)(pfn << 12), store_port);
    return true;
}

bool xen_grant_table_init(void)
{
    struct gnttab_query_size query = {.dom = DOMID_SELF};

    if(hypercall(__HYPERVISOR_grant_table_op, GNTTABOP_query_size, (uint64_t)&query, 1) != 0 || query.status != 0 ||
       query.max_nr_frames == 0)
    {
        dos64k_log(DRV_NAME ": the grant table's size cannot be read");
        return false;
    }

    uint64_t physical;
    void    *frame = dos64k_dma_alloc(4096, &physical);

    if(!frame) return false;

    struct xen_add_to_physmap map = {
        .domid = DOMID_SELF,
        .space = XENMAPSPACE_grant_table,
        .idx   = 0,
        .gpfn  = physical >> 12,
    };

    if(hypercall(__HYPERVISOR_memory_op, XENMEM_add_to_physmap, (uint64_t)&map, 0) != 0)
    {
        dos64k_log(DRV_NAME ": the grant table cannot be mapped");
        dos64k_dma_free(frame, 4096);
        return false;
    }

    // The page is Xen's from now on, and stays where it is: it is never given back to the kernel.
    grant_table = frame;
    grant_limit = 4096 / sizeof(struct grant_entry_v1);
    dos64k_log(DRV_NAME ": grant table frame at %llx, %u of %u frames", (unsigned long long)physical, query.nr_frames,
               query.max_nr_frames);
    return true;
}

int64_t xen_grant(uint64_t physical, domid_t domid, bool readonly)
{
    if(!grant_table || grant_next >= grant_limit) return -1;

    uint32_t                        ref   = grant_next++;
    volatile struct grant_entry_v1 *entry = &grant_table[ref];

    // The frame and domain first, then the flags that make the entry valid.
    entry->frame = (uint32_t)(physical >> 12);
    entry->domid = domid;
    wmb();
    entry->flags = GTF_permit_access | (readonly ? GTF_readonly : 0);
    wmb();
    return ref;
}

int64_t xen_evtchn_alloc_unbound(domid_t remote)
{
    struct evtchn_alloc_unbound op = {.dom = DOMID_SELF, .remote_dom = remote};

    if(hypercall(__HYPERVISOR_event_channel_op, EVTCHNOP_alloc_unbound, (uint64_t)&op, 0) != 0) return -1;

    return op.port;
}

/// Events by interrupt: the shared info page's bits, and a handler for each bound port.

#define BOUND_PORTS 8

static volatile uint8_t *shared;
static int               upcall_vector = -1;

static struct
{
    evtchn_port_t port;
    void (*handler)(void *context);
    void *context;
} bound[BOUND_PORTS];

/** Xen's upcall, in the interrupt: each pending, unmasked port's handler, its pending bit cleared first. */
static void upcall(void *unused)
{
    (void)unused;

    shared[SHARED_VCPU_UPCALL_PENDING] = 0;

    uint64_t selector =
        __atomic_exchange_n((volatile uint64_t *)(shared + SHARED_VCPU_PENDING_SEL), 0, __ATOMIC_SEQ_CST);

    while(selector)
    {
        unsigned           word    = (unsigned)__builtin_ctzll(selector);
        volatile uint64_t *pending = (volatile uint64_t *)(shared + SHARED_EVTCHN_PENDING) + word;
        volatile uint64_t *mask    = (volatile uint64_t *)(shared + SHARED_EVTCHN_MASK) + word;
        uint64_t           ports   = __atomic_load_n(pending, __ATOMIC_SEQ_CST) & ~*mask;

        selector &= selector - 1;

        while(ports)
        {
            unsigned bit = (unsigned)__builtin_ctzll(ports);

            ports &= ports - 1;
            __atomic_fetch_and(pending, ~(1ULL << bit), __ATOMIC_SEQ_CST);

            evtchn_port_t port = word * 64 + bit;

            for(int i = 0; i < BOUND_PORTS; i++)
                if(bound[i].handler && bound[i].port == port) bound[i].handler(bound[i].context);
        }
    }
}

bool xen_events_init(void)
{
    if(shared) return true;

    uint64_t physical;
    void    *page = dos64k_dma_alloc(4096, &physical);

    if(!page) return false;

    struct xen_add_to_physmap map = {
        .domid = DOMID_SELF,
        .space = XENMAPSPACE_shared_info,
        .idx   = 0,
        .gpfn  = physical >> 12,
    };

    if(hypercall(__HYPERVISOR_memory_op, XENMEM_add_to_physmap, (uint64_t)&map, 0) != 0)
    {
        dos64k_log(DRV_NAME ": the shared info page cannot be mapped");
        dos64k_dma_free(page, 4096);
        return false;
    }

    // The page is Xen's from now on: it is never given back.
    shared = page;

    if((upcall_vector = dos64k_vector_interrupt(upcall, NULL)) < 0)
    {
        dos64k_log(DRV_NAME ": no interrupt vector for Xen's events");
        return false;
    }

    struct xen_hvm_param param = {
        .domid = DOMID_SELF, .index = HVM_PARAM_CALLBACK_IRQ, .value = HVM_PARAM_CALLBACK_TYPE_VECTOR(upcall_vector)};

    if(hypercall(__HYPERVISOR_hvm_op, HVMOP_set_param, (uint64_t)&param, 0) != 0)
    {
        dos64k_log(DRV_NAME ": Xen does not take vector %d for its events", upcall_vector);
        dos64k_vector_interrupt_free(upcall_vector);
        upcall_vector = -1;
        return false;
    }

    dos64k_log(DRV_NAME ": events on vector %d, shared info at %llx", upcall_vector, (unsigned long long)physical);
    return true;
}

bool xen_evtchn_bind(evtchn_port_t port, void (*handler)(void *context), void *context)
{
    for(int i = 0; i < BOUND_PORTS; i++)
        if(!bound[i].handler)
        {
            bound[i].port    = port;
            bound[i].context = context;
            __atomic_store_n(&bound[i].handler, handler, __ATOMIC_SEQ_CST);

            struct evtchn_unmask op = {.port = port};

            hypercall(__HYPERVISOR_event_channel_op, EVTCHNOP_unmask, (uint64_t)&op, 0);
            return true;
        }

    return false;
}

void xen_evtchn_send(evtchn_port_t port)
{
    struct evtchn_send op = {.port = port};

    hypercall(__HYPERVISOR_event_channel_op, EVTCHNOP_send, (uint64_t)&op, 0);
}

void xen_evtchn_close(evtchn_port_t port)
{
    struct evtchn_close op = {.port = port};

    hypercall(__HYPERVISOR_event_channel_op, EVTCHNOP_close, (uint64_t)&op, 0);
}

/// The XenStore.

/** Puts @p length bytes in the request ring, waiting for room: false when the XenStore does not take them. */
static bool xs_put(const void *data, uint32_t length)
{
    const char *from    = data;
    unsigned    waiting = 0;

    while(length)
    {
        uint32_t cons = store->req_cons, prod = store->req_prod;

        mb();

        uint32_t room = XENSTORE_RING_SIZE - (prod - cons);

        if(room == 0 || room > XENSTORE_RING_SIZE)
        {
            xen_evtchn_send(store_port);

            if(waiting++ >= XS_TIMEOUT) return false;

            dos64k_sleep(1);
            continue;
        }

        uint32_t at    = prod & (XENSTORE_RING_SIZE - 1);
        uint32_t chunk = min(min(room, length), XENSTORE_RING_SIZE - at);

        for(uint32_t i = 0; i < chunk; i++) store->req[at + i] = from[i];

        wmb();
        store->req_prod = prod + chunk;
        from += chunk;
        length -= chunk;
    }

    return true;
}

/**
 * Takes @p length bytes from the response ring, waiting for them, into @p data, or drops them when it is NULL: false
 * when the XenStore does not send them.
 */
static bool xs_get(void *data, uint32_t length)
{
    char    *to      = data;
    unsigned waiting = 0;

    while(length)
    {
        uint32_t cons = store->rsp_cons, prod = store->rsp_prod;

        mb();

        uint32_t ready = prod - cons;

        if(ready == 0 || ready > XENSTORE_RING_SIZE)
        {
            if(waiting++ >= XS_TIMEOUT) return false;

            dos64k_sleep(1);
            continue;
        }

        uint32_t at    = cons & (XENSTORE_RING_SIZE - 1);
        uint32_t chunk = min(min(ready, length), XENSTORE_RING_SIZE - at);

        for(uint32_t i = 0; i < chunk; i++)
        {
            char c = store->rsp[at + i];

            if(to) *to++ = c;
        }

        mb();
        store->rsp_cons = cons + chunk;
        length -= chunk;

        // The XenStore may be waiting for room to write the rest.
        xen_evtchn_send(store_port);
    }

    return true;
}

/**
 * Sends a request of @p type about @p path, with @p value after it for a write, and waits for its answer, which goes in
 * @p reply, NUL-terminated and cut to @p size: its length, or -1 on errors, which are logged when @p quiet is false.
 */
static int64_t xs_request(uint32_t type, const char *path, const char *value, char *reply, size_t size, bool quiet)
{
    if(!store) return -1;

    size_t             path_length  = strlen(path) + 1;
    size_t             value_length = value ? strlen(value) : 0;
    struct xsd_sockmsg header       = {
        .type   = type,
        .req_id = ++store_request,
        .tx_id  = 0,
        .len    = (uint32_t)(path_length + value_length),
    };

    if(header.len > XENSTORE_PAYLOAD_MAX) return -1;

    if(!xs_put(&header, sizeof(header)) || !xs_put(path, (uint32_t)path_length) ||
       (value_length && !xs_put(value, (uint32_t)value_length)))
    {
        dos64k_log(DRV_NAME ": the XenStore takes no requests");
        return -1;
    }

    xen_evtchn_send(store_port);

    for(;;)
    {
        struct xsd_sockmsg answer;

        if(!xs_get(&answer, sizeof(answer)) || answer.len > XENSTORE_PAYLOAD_MAX)
        {
            dos64k_log(DRV_NAME ": the XenStore does not answer about %s", path);
            return -1;
        }

        // Watch events and stray answers are dropped.
        if(answer.type == XS_WATCH_EVENT || answer.req_id != header.req_id)
        {
            if(!xs_get(NULL, answer.len)) return -1;

            continue;
        }

        uint32_t kept = (uint32_t)min((size_t)answer.len, size - 1);

        if(!xs_get(reply, kept) || !xs_get(NULL, answer.len - kept)) return -1;

        reply[kept] = 0;

        if(answer.type == XS_ERROR)
        {
            if(!quiet) dos64k_log(DRV_NAME ": XenStore error %s about %s", reply, path);

            return -1;
        }

        return kept;
    }
}

bool xs_read(const char *path, char *value, size_t size)
{ return xs_request(XS_READ, path, NULL, value, size, true) >= 0; }

bool xs_read_number(const char *path, uint64_t *value)
{
    char text[24];

    if(!xs_read(path, text, sizeof(text)) || !text[0]) return false;

    uint64_t n = 0;

    for(const char *s = text; *s; s++)
    {
        if(*s < '0' || *s > '9') return false;

        n = n * 10 + (uint64_t)(*s - '0');
    }

    *value = n;
    return true;
}

bool xs_write(const char *path, const char *value)
{
    char reply[16];

    return xs_request(XS_WRITE, path, value, reply, sizeof(reply), false) >= 0;
}

bool xs_write_number(const char *path, uint64_t value)
{
    char text[24];

    dos64k_format(text, sizeof(text), "%llu", (unsigned long long)value);
    return xs_write(path, text);
}

int xs_directory(const char *path, char *list, size_t size)
{
    int64_t length = xs_request(XS_DIRECTORY, path, NULL, list, size, true);

    if(length < 0) return -1;

    int count = 0;

    for(int64_t i = 0; i < length; i++)
        if(list[i] == 0) count++;

    return count;
}

int xs_wait_state(const char *path, unsigned states, unsigned milliseconds)
{
    uint64_t state = 0;

    for(unsigned waited = 0;; waited += 10)
    {
        if(!xs_read_number(path, &state)) return -1;

        if((state < 32 && (states & (1u << state))) || waited >= milliseconds) return (int)state;

        dos64k_sleep(10);
    }
}