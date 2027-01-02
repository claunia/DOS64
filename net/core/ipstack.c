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
 * @file ipstack.c
 * @brief The kernel's TCP/IP stack: the protocols beside it, over the cards drivers add, configured from NET.CFG
 * (D129).
 *
 * Frames come in from the drivers' deferred work and go out through netif_transmit(); the stack ticks every
 * NET_TICK_MS from deferred work. The network's system calls, group 0x0C from 0x40, are here.
 */

#include <base/string.h>
#include <dos64/syscalls.h>
#include <net/addr.h>
#include <net/dhcp.h>
#include <net/dns.h>
#include <net/stack.h>

#include "console/con.h"
#include "core/log.h"
#include "core/startup.h"
#include "core/syscall.h"
#include "core/work.h"
#include "dev/timer.h"
#include "ipstack.h"
#include "mm/kheap.h"
#include "netif.h"

#define ECHO_ID     0xD064
#define MAX_TIMEOUT 60000

_Static_assert(DOS64_NET_ECHO_MAX == NET_ICMP_ECHO_MAX, "the echo call sends what ICMP does");

static net_stack stack;
static net_dhcp  dhcp[NET_MAX_INTERFACES];  ///< By the stack's slot.
static net_dns   dns;
static bool      started;
static bool      tick_queued;
static bool      loop_queued;
static uint64_t  last_tick;

/** The echo request a program waits for, and what came back. */
static struct
{
    bool           waiting, answered;
    uint16_t       sequence;
    net_icmp_event event;
    uint16_t       length;
} echo;

static bool transmit(void *context, int index, const void *frame, size_t length)
{
    (void)context;
    return netif_transmit(index, frame, length);
}

static uint64_t milliseconds(void *context)
{
    (void)context;
    return timer_ticks();
}

static void *allocate(void *context, size_t bytes)
{
    (void)context;
    return kmalloc(bytes);
}

static void release_memory(void *context, void *block)
{
    (void)context;
    kfree(block);
}

static void run_loopback(void *argument)
{
    (void)argument;
    loop_queued = false;
    net_loopback_run(&stack);
}

/** Delivers what waits on the loopback interface from deferred work, which every system call and wait runs. */
static void looped(void *context)
{
    (void)context;

    if(!loop_queued) loop_queued = work_defer(run_loopback, NULL);
}

static void receive(int index, const uint8_t *frame, size_t length) { net_input(&stack, index, frame, length); }

static void icmp_event(void *context, const net_icmp_event *event)
{
    (void)context;

    if(!echo.waiting || echo.answered || event->id != ECHO_ID || event->sequence != echo.sequence) return;

    echo.event    = *event;
    echo.length   = (uint16_t)event->length;
    echo.answered = true;
}

/** Says in the log when DHCP asks again, so that a server that does not answer is seen. */
static void log_dhcp_progress(int slot)
{
    static uint8_t logged[NET_MAX_INTERFACES];
    net_dhcp      *d = &dhcp[slot];

    if(d->tries == logged[slot]) return;

    logged[slot] = d->tries;

    const dos64_net_device *device = netif_get(stack.interfaces[slot].index);

    if(d->tries < 2 || !device) return;

    if(d->state == DHCP_SELECTING)
        klog("net", "%s: no DHCP offer yet: DISCOVER sent again (try %u)", device->name, d->tries);
    else if(d->state == DHCP_REQUESTING)
        klog("net", "%s: no DHCP answer to REQUEST yet: sent again (try %u)", device->name, d->tries);
}

static void run_tick(void *argument)
{
    (void)argument;
    tick_queued = false;
    net_tick(&stack);
    net_tcp_tick(&stack);

    for(int slot = 0; slot < NET_MAX_INTERFACES; slot++)
    {
        net_dhcp_tick(&stack, &dhcp[slot]);
        log_dhcp_progress(slot);
    }

    net_dns_tick(&stack, &dns);

    // Should the queue of deferred work have had no room for it.
    if(stack.loop_first) looped(NULL);
}

static void on_tick(uint64_t ticks)
{
    if(tick_queued || ticks - last_tick < NET_TICK_MS) return;

    last_tick   = ticks;
    tick_queued = work_defer(run_tick, NULL);
}

void ipstack_start(void)
{
    if(started) return;

    net_platform platform = {transmit, milliseconds, NULL, allocate, release_memory, looped};

    net_init(&stack, &platform);
    net_icmp_init(&stack, icmp_event, NULL);
    net_udp_init(&stack);
    net_tcp_init(&stack);
    net_igmp_init(&stack);
    net_dns_init(&dns);
    netif_set_receiver(receive);
    timer_on_tick(on_tick);
    started = true;
}

/** NET.CFG's Protocol TCPIP section that configures @p device, by its BIND or its place among the cards; or NULL. */
static const netcfg_tcpip *section_of(const dos64_net_device *device)
{
    const char *drivers[NETIF_MAX];

    for(int i = 0; i < NETIF_MAX; i++)
    {
        const dos64_net_device *card = netif_get(i);

        drivers[i] = card ? card->driver : NULL;
    }

    return netcfg_find_tcpip(netif_config(), drivers, NETIF_MAX, (unsigned)device->index);
}

static void dhcp_changed(void *context, const net_dhcp *d)
{
    dos64_net_device *device = context;
    char              address[NET_IPV4_TEXT], netmask[NET_IPV4_TEXT], router[NET_IPV4_TEXT];

    if(!d->address)
    {
        klog("net", "%s: the DHCP lease is over", device->name);
        return;
    }

    klog("net", "%s: DHCP gave address %s, netmask %s, router %s, lease %u s", device->name,
         net_format_ipv4(d->address, address), net_format_ipv4(d->netmask, netmask), net_format_ipv4(d->router, router),
         d->lease);
}

/** The first DHCP client with a lease; else NULL. */
static const net_dhcp *bound_dhcp(void)
{
    for(int slot = 0; slot < NET_MAX_INTERFACES; slot++)
        if(dhcp[slot].state >= DHCP_BOUND && dhcp[slot].address) return &dhcp[slot];

    return NULL;
}

/**
 * The DNS servers to ask, and the domain: those of the first NET.CFG section that gives them, or else the first DHCP
 * lease's. Returns how many servers.
 */
static uint8_t dns_servers(uint32_t servers[NET_DNS_SERVERS], const char **domain)
{
    const netcfg       *config = netif_config();
    const net_dhcp     *d      = bound_dhcp();
    const netcfg_tcpip *named  = NULL;
    uint8_t             count  = 0;

    *domain = NULL;

    for(unsigned t = 0; t < config->tcpip_count; t++)
    {
        if(!named && config->tcpip[t].dns_count) named = &config->tcpip[t];

        if(!*domain && config->tcpip[t].domain[0]) *domain = config->tcpip[t].domain;
    }

    if(named)
        for(; count < named->dns_count && count < NET_DNS_SERVERS; count++) servers[count] = named->dns[count];
    else if(d)
        for(; count < d->dns_count && count < NET_DNS_SERVERS; count++) servers[count] = d->dns[count];

    if(!*domain && d && d->domain[0]) *domain = d->domain;

    return count;
}

/** The name DHCP sends for a card: its section's HOST_NAME, or the computer's, CONFIG.SYS's HOSTNAME (D390). */
static const char *host_name_of(const netcfg_tcpip *tcpip)
{ return tcpip->host_name[0] ? tcpip->host_name : startup_host_name(); }

void ipstack_interface_added(dos64_net_device *device)
{
    ipstack_start();

    int slot = net_interface_add(&stack, device->index, device->mac, device->mtu);

    if(slot < 0)
    {
        klog("net", "%s: the stack has no room for it", device->name);
        return;
    }

    const netcfg_tcpip *tcpip = section_of(device);

    if(!tcpip)
    {
        klog("net", "%s: no TCP/IP section of NET.CFG configures it: it has no address", device->name);
        return;
    }

    if(tcpip->dhcp)
    {
        klog("net", "%s: asking DHCP for an address", device->name);
        net_dhcp_start(&stack, &dhcp[slot], slot, host_name_of(tcpip), dhcp_changed, device);
        return;
    }

    char address[NET_IPV4_TEXT], netmask[NET_IPV4_TEXT], router[NET_IPV4_TEXT];

    net_interface_set_ipv4(&stack, slot, tcpip->address, tcpip->netmask, tcpip->router);
    klog("net", "%s: address %s, netmask %s, router %s", device->name,
         net_format_ipv4(stack.interfaces[slot].address, address),
         net_format_ipv4(stack.interfaces[slot].netmask, netmask), net_format_ipv4(tcpip->router, router));
}

void ipstack_interface_removed(dos64_net_device *device)
{
    if(!started) return;

    int slot = net_interface_slot(&stack, device->index);

    if(slot >= 0) net_dhcp_stop(&stack, &dhcp[slot]);

    net_interface_remove(&stack, device->index);
}

/** Copies @p bytes of a structure whose first field is its size to the program, as much as it has room for. */
static int64_t write_sized(void *to, const void *from, size_t bytes)
{
    uint32_t size;
    int64_t  r = user_read(&size, to, sizeof(size));

    if(r < 0) return r;

    if(size < sizeof(size)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    return user_write(to, from, size < bytes ? size : bytes);
}

/** The interface of a program's index, which counts the interfaces there are, skipping free places; or NULL. */
static dos64_net_device *device_at(uint64_t index)
{
    for(int i = 0, n = 0; i < NETIF_MAX; i++)
        if(netif_get(i) && (uint64_t)n++ == index) return netif_get(i);

    return NULL;
}

static int64_t sys_interface(syscall_frame *frame)
{
    dos64_net_device *device = device_at(SYSCALL_ARG0(frame));

    if(!device) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    const netif_stats  *stats = netif_stats_of(device->index);
    const netcfg_tcpip *tcpip = section_of(device);
    dos64_net_interface info  = {.size = sizeof(info), .mtu = device->mtu, .link = netif_carrier(device->index)};

    base_strlcpy(info.name, device->name, sizeof(info.name));
    base_strlcpy(info.driver, device->driver, sizeof(info.driver));
    base_memcpy(info.mac, device->mac, 6);

    int slot = started ? net_interface_slot(&stack, device->index) : -1;

    if(slot >= 0)
    {
        const net_interface *i = &stack.interfaces[slot];

        info.address = i->address;
        info.netmask = i->netmask;
        info.router  = i->router;

        if(tcpip)
        {
            const char     *domain = NULL;
            const net_dhcp *d      = &dhcp[slot];

            info.dhcp = tcpip->dhcp;
            dns_servers(info.dns, &domain);
            base_strlcpy(info.host_name, host_name_of(tcpip), sizeof(info.host_name));

            if(domain) base_strlcpy(info.domain, domain, sizeof(info.domain));

            if(d->state >= DHCP_BOUND && d->address)
            {
                uint64_t held = (timer_ticks() - d->bound_at) / 1000;

                info.dhcp_server = d->server;

                for(int n = 0; n < 3; n++) info.ntp[n] = d->ntp[n];

                info.lease           = d->lease;
                info.lease_remaining = d->lease == 0xFFFFFFFFu ? d->lease
                                       : held < d->lease       ? (uint32_t)(d->lease - held)
                                                               : 0;
            }
        }
    }

    info.rx_packets = stats->rx_packets;
    info.rx_bytes   = stats->rx_bytes;
    info.rx_dropped = stats->rx_dropped;
    info.tx_packets = stats->tx_packets;
    info.tx_bytes   = stats->tx_bytes;
    info.tx_errors  = stats->tx_errors + stats->tx_dropped;

    return write_sized((void *)SYSCALL_ARG1(frame), &info, sizeof(info));
}

static int64_t sys_echo(syscall_frame *frame)
{
    dos64_net_echo request = {0};
    void          *user    = (void *)SYSCALL_ARG0(frame);
    int64_t        r       = user_read(&request, user, sizeof(uint32_t));

    if(r < 0) return r;

    if(request.size < sizeof(request)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if((r = user_read(&request, user, sizeof(request))) < 0) return r;

    if(request.length > DOS64_NET_ECHO_MAX || request.timeout > MAX_TIMEOUT)
        return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    // The data is the alphabet over and over, as other systems' PING sends, in a buffer of the request's: up to 64 KiB,
    // neither on the kernel's stack nor kept between requests.
    uint8_t *data = request.length ? kmalloc(request.length) : NULL;

    if(request.length && !data) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    for(uint16_t i = 0; i < request.length; i++) data[i] = (uint8_t)('a' + i % 23);

    ipstack_start();
    echo.waiting  = true;
    echo.answered = false;
    echo.sequence++;

    uint64_t   sent = timer_microseconds();
    net_result result =
        net_icmp_echo(&stack, request.destination, ECHO_ID, echo.sequence, request.ttl, data, request.length);

    kfree(data);

    request.result = DOS64_ECHO_TIMEOUT;

    if(result == NET_NO_ROUTE)
        request.result = DOS64_ECHO_NO_ROUTE;
    else if(result == NET_OK || result == NET_QUEUED)
    {
        uint64_t until = timer_ticks() + request.timeout;

        while(!echo.answered && timer_ticks() < until) kernel_wait();
    }

    if(echo.answered)
    {
        request.microseconds = (uint32_t)(timer_microseconds() - sent);
        request.from         = echo.event.from;
        request.code         = echo.event.code;
        request.reply_ttl    = echo.event.ttl;
        request.reply_length = echo.length;
        request.result       = echo.event.type == NET_ICMP_ECHO_REPLY      ? DOS64_ECHO_REPLY
                               : echo.event.type == NET_ICMP_TIME_EXCEEDED ? DOS64_ECHO_TIME_EXCEEDED
                                                                           : DOS64_ECHO_UNREACHABLE;
    }

    echo.waiting = false;
    return user_write(user, &request, sizeof(request));
}

int64_t ipstack_resolve(const char *name, uint32_t *addresses, uint32_t count)
{
    ipstack_start();

    uint32_t    servers[NET_DNS_SERVERS] = {0};
    const char *domain;
    uint8_t     server_count = dns_servers(servers, &domain);

    net_dns_lookup(&stack, &dns, name, servers, server_count, domain);

    // One lookup at a time, as one program runs at a time: the program waits for it.
    while(dns.state == DNS_PENDING) kernel_wait();

    if(dns.state == DNS_NOT_FOUND) return SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND);

    if(dns.state != DNS_DONE) return SYSCALL_ERROR(DOS64_E_NOT_READY);

    if(count > dns.address_count) count = dns.address_count;

    base_memcpy(addresses, dns.addresses, count * sizeof(uint32_t));
    return count;
}

static int64_t sys_resolve(syscall_frame *frame)
{
    char     name[NET_DNS_NAME];
    uint32_t addresses[NET_DNS_ADDRESSES];
    uint64_t count = SYSCALL_ARG2(frame);
    int64_t  r     = user_string(name, (const char *)SYSCALL_ARG0(frame), sizeof(name));

    if(r < 0) return r;

    if(count == 0) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if((r = ipstack_resolve(name, addresses, count > NET_DNS_ADDRESSES ? NET_DNS_ADDRESSES : (uint32_t)count)) < 0)
        return r;

    int64_t w = user_write((void *)SYSCALL_ARG1(frame), addresses, (size_t)r * sizeof(uint32_t));

    return w < 0 ? w : r;
}

static bool dhcp_settled(int slot) { return dhcp[slot].state == DHCP_BOUND || dhcp[slot].state == DHCP_OFF; }

static int64_t sys_dhcp(syscall_frame *frame)
{
    dos64_net_device *device = device_at(SYSCALL_ARG0(frame));

    if(!device) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    ipstack_start();

    int                 slot  = net_interface_slot(&stack, device->index);
    const netcfg_tcpip *tcpip = section_of(device);

    if(slot < 0 || !tcpip || !tcpip->dhcp) return SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);

    net_dhcp_stop(&stack, &dhcp[slot]);

    if(SYSCALL_ARG1(frame) == DOS64_DHCP_RELEASE) return 0;

    if(SYSCALL_ARG1(frame) != DOS64_DHCP_RENEW) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    net_dhcp_start(&stack, &dhcp[slot], slot, host_name_of(tcpip), dhcp_changed, device);

    uint64_t until = timer_ticks() + 10000;

    while(!dhcp_settled(slot) && timer_ticks() < until)
    {
        if(con_break_pending()) return SYSCALL_ERROR(DOS64_E_INTERRUPTED);

        kernel_wait();
    }

    return dhcp[slot].state == DHCP_BOUND ? 0 : SYSCALL_ERROR(DOS64_E_TIMED_OUT);
}

net_stack *ipstack_stack(void)
{
    ipstack_start();
    return &stack;
}

void ipstack_syscalls_init(void)
{
    syscall_register(DOS64_SYS_NET_RESOLVE, sys_resolve);
    syscall_register(DOS64_SYS_NET_DHCP, sys_dhcp);
    syscall_register(DOS64_SYS_NET_INTERFACE, sys_interface);
    syscall_register(DOS64_SYS_NET_ECHO, sys_echo);
}