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
 * @file ehci.c
 * @brief The EHCI (USB 2) host controller driver.
 *
 * Each endpoint is a queue head: control and bulk ones in the asynchronous schedule, interrupt ones in the periodic
 * schedule, which every frame of the frame list reaches. Transfers are queued as transfer descriptors and waited for by
 * looking at them; interrupt IN endpoints that are listened to, and the ports' changes, are looked at on each timer
 * tick (D072). High speed devices stay with EHCI; the ports of full and low speed ones are handed to the companion
 * controllers (OHCI or UHCI), and behind high speed hubs their transfers are split by the hub's transaction translator.
 */

#include <base/format.h>
#include <base/string.h>

#include "arch/cpu.h"
#include "bus/pci.h"
#include "core.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/timer.h"
#include "ehci.h"
#include "iso.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"

#define MAX_CONTROLLERS 4
#define MAX_PORTS       15
#define FRAMES          1024
#define TD_BYTES        (5 * PAGE_SIZE)  ///< What one transfer descriptor moves from a page aligned buffer.
#define BULK_BYTES      0x10000          ///< A bulk endpoint's bounce buffer: a transfer of four descriptors.
#define BELOW_4G        0x100000000ULL
#define MAX_STREAMS     8    ///< Isochronous streams a controller runs at once.
#define ISO_TD_BYTES    128  ///< Room for an iTD with its 64-bit pointers, or an siTD.
#define ISO_LEAD        3    ///< Frames ahead of the current one that a stream that starts or fell behind is queued at.

// Capability registers.
#define CAP_LENGTH    0x00
#define CAP_VERSION   0x02
#define CAP_HCSPARAMS 0x04
#define CAP_HCCPARAMS 0x08

// Operational registers.
#define OP_USBCMD     0x00
#define OP_USBSTS     0x04
#define OP_USBINTR    0x08
#define OP_FRINDEX    0x0C
#define OP_SEGMENT    0x10
#define OP_PERIODIC   0x14
#define OP_ASYNC      0x18
#define OP_CONFIGFLAG 0x40
#define OP_PORTSC     0x44  ///< And 4 more for each port after the first.

#define CMD_RUN      (1U << 0)
#define CMD_RESET    (1U << 1)
#define CMD_PERIODIC (1U << 4)
#define CMD_ASYNC    (1U << 5)
#define CMD_IAAD     (1U << 6)  ///< Interrupt on Async Advance doorbell.
#define CMD_ITC_8    (8U << 16)

#define STS_PCD    (1U << 2)  ///< Port change detect.
#define STS_IAA    (1U << 5)
#define STS_HALTED (1U << 12)

#define PARAMS_PPC (1U << 4)  ///< Ports have power switches.

#define LEGSUP_BIOS (1U << 16)
#define LEGSUP_OS   (1U << 24)

// Ports.
#define PORT_CCS    (1U << 0)
#define PORT_CSC    (1U << 1)
#define PORT_PE     (1U << 2)
#define PORT_PEC    (1U << 3)
#define PORT_OCC    (1U << 5)
#define PORT_PR     (1U << 8)
#define PORT_LINE   (3U << 10)
#define PORT_LINE_K (1U << 10)  ///< A low speed device's idle line.
#define PORT_PP     (1U << 12)
#define PORT_OWNER  (1U << 13)  ///< The port belongs to a companion controller.
#define PORT_W1C    (PORT_CSC | PORT_PEC | PORT_OCC)

// Link pointers.
#define LINK_END  (1U << 0)
#define LINK_QH   (1U << 1)
#define LINK_SITD (2U << 1)
#define LINK_TYPE (3U << 1)

// Queue head dwords; the transfer overlay starts at QH_NEXT, as a transfer descriptor's dwords from 0.
#define QH_LINK  0
#define QH_CHARS 1
#define QH_CAPS  2
#define QH_NEXT  4
#define QH_ALT   5
#define QH_TOKEN 6

#define CHARS_DTC     (1U << 14)  ///< The toggle comes from each transfer descriptor.
#define CHARS_HEAD    (1U << 15)  ///< The head of the asynchronous schedule.
#define CHARS_CONTROL (1U << 27)  ///< A full or low speed control endpoint.
#define CAPS_MULT_1   (1U << 30)

// Transfer descriptor token.
#define TOKEN_ACTIVE (1U << 7)
#define TOKEN_HALTED (1U << 6)
#define TOKEN_OUT    (0U << 8)
#define TOKEN_IN     (1U << 8)
#define TOKEN_SETUP  (2U << 8)
#define TOKEN_CERR   (3U << 10)
#define TOKEN_IOC    (1U << 15)
#define TOKEN_TOGGLE (1U << 31)

// An endpoint's page: its queue head, then its transfer descriptors, then a control transfer's setup packet.
#define PAGE_QH     0
#define PAGE_TD     128
#define TD_SIZE     64
#define PAGE_SETUP  512
#define TD_SETUP    0
#define TD_DATA     1
#define TD_STATUS   2
#define TD_TRANSFER 0
#define TD_IDLE 5  ///< Never active: where a bulk transfer's short packet leads, so that its other descriptors wait.

// Endpoint speeds in a queue head.
#define EPS_FULL 0
#define EPS_LOW  1
#define EPS_HIGH 2

typedef struct ehci_controller ehci_controller;
typedef struct ehci_endpoint   ehci_endpoint;

/**
 * An isochronous endpoint's stream (D347): a descriptor for each frame it moves packets in, put in the frame list's
 * entry for that frame, ahead of the periodic schedule's queue heads, and taken out once the frame has passed. A high
 * speed endpoint has iTDs, each with the packets of the microframes of its frame that the interval asks for; a full
 * speed one behind a high speed hub's transaction translator has siTDs, one packet each. The descriptors queued are
 * a run from the oldest.
 */
typedef struct
{
    usb_iso_callback callback;
    void            *context;
    volatile bool    running;
    bool             in;
    bool             split;    ///< siTDs.
    uint8_t          per_td;   ///< Packets a descriptor carries.
    uint8_t          step;     ///< Microframes between them.
    uint16_t         packets;  ///< A multiple of per_td.
    uint32_t         packet_size;
    uint32_t         region;  ///< A descriptor's part of the buffer: an iTD's from a page boundary.
    uint8_t         *buffer;
    uint64_t         buffer_physical;
    uint32_t         buffer_pages;
    uint8_t         *tds;  ///< USB_ISO_PACKETS_MAX of ISO_TD_BYTES, below 4 GiB.
    uint64_t         tds_physical;
    uint16_t         head, queued;                  ///< The oldest descriptor queued, and how many are.
    uint64_t         frames[USB_ISO_PACKETS_MAX];   ///< The frame each descriptor queued is in.
    uint32_t         lengths[USB_ISO_PACKETS_MAX];  ///< What each packet queued asked to move.
    iso_clock        clock;                         ///< In frames.
    uint64_t         frame;                         ///< The controller's frame number, made 64 bits long.
} ehci_iso;

struct ehci_endpoint
{
    ehci_controller *hc;
    usb_device      *device;
    uint8_t          address;  ///< The endpoint's: number, and 0x80 for IN.
    uint8_t          type;     ///< USB_ENDPOINT_*.
    uint8_t          interval;
    uint16_t         max_packet;  ///< With a high speed endpoint's extra transactions in bits 11 and 12.
    bool             periodic;
    ehci_endpoint   *next;  ///< In its schedule, as the hardware links them.

    uint8_t *page;
    uint64_t page_physical;
    uint8_t *buffer;
    uint64_t buffer_physical;
    uint32_t buffer_size;

    // Listening: each report goes to the callback, and the transfer is queued again.
    usb_report_callback callback;
    void               *context;
    uint16_t            length;
    ehci_endpoint      *next_listening;

    ehci_iso *iso;  ///< An isochronous endpoint's stream, which has no queue head.
};

typedef struct
{
    ehci_endpoint *endpoints[32];  ///< Endpoint n OUT is 2n, n IN is 2n + 1, 0 is endpoint 0.
} device_state;

struct ehci_controller
{
    usb_host          host;
    const pci_device *pci;
    volatile uint8_t *cap, *op;
    uint32_t          ports, companions;
    bool              ac64;
    bool              running;

    uint32_t          *frames;
    volatile uint32_t *async_head, *periodic_head;  ///< Queue heads that do nothing, so the schedules are never empty.
    uint64_t           heads_physical;

    ehci_endpoint *async;     ///< The queue heads after async_head.
    ehci_endpoint *periodic;  ///< The queue heads after periodic_head.
    ehci_endpoint *volatile listening;
    ehci_endpoint *volatile streams[MAX_STREAMS];  ///< Isochronous endpoints, looked at on each tick.

    bool        addresses[128];
    usb_device *roots[MAX_PORTS + 1];

    volatile bool ports_changed;
    volatile bool port_work_queued;
    bool          ready;         ///< The first scan of the ports is done: changes are looked at as they come.
    bool          in_port_work;  ///< Waits run pending work: the port work must not run inside itself.
};

static ehci_controller controllers[MAX_CONTROLLERS];
static uint32_t        controller_count;

static ehci_controller *of(const usb_device *d) { return d->host->data; }

// ----- Registers

static uint32_t read32(volatile uint8_t *base, uint32_t reg) { return *(volatile uint32_t *)(base + reg); }

static void write32(volatile uint8_t *base, uint32_t reg, uint32_t value)
{ *(volatile uint32_t *)(base + reg) = value; }

static uint32_t port_read(ehci_controller *hc, uint32_t port) { return read32(hc->op, OP_PORTSC + 4 * (port - 1)); }

/**
 * Writes a port's status and control: sets @p set and clears @p clear, leaving the other bits as they are. The changes
 * are cleared only when @p set has them; writing the enable bit as it reads keeps the port enabled.
 */
static void port_write(ehci_controller *hc, uint32_t port, uint32_t set, uint32_t clear)
{
    uint32_t value = port_read(hc, port) & ~PORT_W1C;

    write32(hc->op, OP_PORTSC + 4 * (port - 1), (value & ~clear) | set);
}

static bool wait_register(volatile uint8_t *base, uint32_t reg, uint32_t mask, uint32_t value, uint32_t milliseconds)
{
    uint64_t until = timer_ticks() + milliseconds;

    while((read32(base, reg) & mask) != value)
    {
        if(timer_ticks() >= until) return false;

        cpu_pause();
    }

    return true;
}

/** Waits without running pending work, for the short delays inside a device's or an endpoint's setup. */
static void spin(uint32_t milliseconds)
{
    uint64_t until = timer_ticks() + milliseconds + 1;

    while(timer_ticks() < until) cpu_pause();
}

// ----- Memory the controller reads and writes

/**
 * Pages for the controller. Its data structures share one 4 GiB segment, which is kept as the first; buffers go
 * anywhere when the controller has 64-bit addressing.
 */
static void *dma_alloc(ehci_controller *hc, uint64_t pages, bool structure, uint64_t *physical)
{
    uint64_t page = pmm_alloc_constrained(pages, PAGE_SIZE, structure || !hc->ac64 ? BELOW_4G : 0);

    if(!page) return NULL;

    void *memory = phys_to_virt(page);

    base_memset(memory, 0, pages * PAGE_SIZE);
    *physical = page;
    return memory;
}

static volatile uint32_t *queue_head(ehci_endpoint *ep) { return (volatile uint32_t *)(ep->page + PAGE_QH); }

static uint32_t queue_head_physical(ehci_endpoint *ep) { return (uint32_t)ep->page_physical + PAGE_QH; }

static volatile uint32_t *td(ehci_endpoint *ep, uint32_t i)
{ return (volatile uint32_t *)(ep->page + PAGE_TD + TD_SIZE * i); }

static uint32_t td_physical(ehci_endpoint *ep, uint32_t i)
{ return (uint32_t)ep->page_physical + PAGE_TD + TD_SIZE * i; }

/** Fills a transfer descriptor, active: @p length bytes at @p buffer, which may cross four page boundaries. */
static void td_fill(ehci_endpoint *ep, uint32_t i, uint32_t next, uint32_t alternate, uint32_t token, uint64_t buffer,
                    uint32_t length)
{
    volatile uint32_t *t = td(ep, i);

    t[0] = next;
    t[1] = alternate;

    for(uint32_t p = 0; p < 5; p++)
    {
        uint64_t address = p ? (buffer & ~(uint64_t)(PAGE_SIZE - 1)) + p * PAGE_SIZE : buffer;

        t[3 + p] = (uint32_t)address;
        t[8 + p] = (uint32_t)(address >> 32);  // 64-bit controllers' extended buffer pointers.
    }

    __sync_synchronize();
    t[2] = token | length << 16 | TOKEN_CERR | TOKEN_ACTIVE;
}

/** The bytes a finished transfer descriptor did not move. */
static uint32_t td_residual(ehci_endpoint *ep, uint32_t i) { return td(ep, i)[2] >> 16 & 0x7FFF; }

// ----- Queue heads and the schedules

static uint32_t endpoint_speed(const usb_device *d)
{ return d->speed == USB_SPEED_HIGH ? EPS_HIGH : d->speed == USB_SPEED_LOW ? EPS_LOW : EPS_FULL; }

/** The endpoint characteristics dword: address, endpoint, speed, packet size. */
static uint32_t characteristics(ehci_endpoint *ep)
{
    uint32_t speed = endpoint_speed(ep->device);
    uint32_t value = ep->device->address | (uint32_t)(ep->address & 15) << 8 | speed << 12 |
                     (uint32_t)(ep->max_packet & 0x7FF) << 16;

    if(ep->type == USB_ENDPOINT_CONTROL)
    {
        value |= CHARS_DTC;

        if(speed != EPS_HIGH) value |= CHARS_CONTROL;
    }

    return value;
}

/**
 * The endpoint capabilities dword. Full and low speed devices go through their high speed hub's transaction
 * translator: its address and port. In the periodic schedule, high speed endpoints run in the microframes of the
 * S-mask, as often as their interval asks within the frame; full and low speed ones start their split in microframe 0
 * and look for its completion in microframes 2 to 4, by the C-mask.
 */
static uint32_t capabilities(ehci_endpoint *ep)
{
    usb_device *d     = ep->device;
    uint32_t    speed = endpoint_speed(d);
    uint32_t    value = speed == EPS_HIGH ? (uint32_t)(1 + (ep->max_packet >> 11 & 3)) << 30 : CAPS_MULT_1;

    if(speed != EPS_HIGH && d->tt_hub) value |= (uint32_t)d->tt_hub->address << 16 | (uint32_t)d->tt_port << 23;

    if(ep->periodic)
    {
        if(speed != EPS_HIGH)
            value |= 0x01 | 0x1C << 8;
        else if(ep->interval <= 1)
            value |= 0xFF;  // Every microframe.
        else if(ep->interval == 2)
            value |= 0x55;
        else if(ep->interval == 3)
            value |= 0x11;
        else
            value |= 0x01;  // Every frame, as often as the frame list goes or more.
    }

    return value;
}

/** Puts a queue head in its schedule, after the schedule's own head. */
static void link(ehci_endpoint *ep)
{
    ehci_controller   *hc   = ep->hc;
    volatile uint32_t *head = ep->periodic ? hc->periodic_head : hc->async_head;
    volatile uint32_t *qh   = queue_head(ep);

    qh[QH_LINK] = head[QH_LINK];
    __sync_synchronize();
    head[QH_LINK] = queue_head_physical(ep) | LINK_QH;

    ehci_endpoint **list = ep->periodic ? &hc->periodic : &hc->async;

    ep->next = *list;
    *list    = ep;
}

/** Takes a queue head out of its schedule, and waits until the controller no longer looks at it. */
static void unlink(ehci_endpoint *ep)
{
    ehci_controller *hc       = ep->hc;
    ehci_endpoint  **list     = ep->periodic ? &hc->periodic : &hc->async;
    ehci_endpoint   *previous = NULL;

    for(ehci_endpoint *e = *list; e && e != ep; e = e->next) previous = e;

    volatile uint32_t *before = previous ? queue_head(previous) : ep->periodic ? hc->periodic_head : hc->async_head;

    before[QH_LINK] = queue_head(ep)[QH_LINK];
    __sync_synchronize();

    if(previous)
        previous->next = ep->next;
    else
        *list = ep->next;

    ep->next = NULL;

    if(!hc->running) return;

    if(ep->periodic)
    {
        spin(2);  // The frame that may have reached it ends.
        return;
    }

    // The controller says when it has let go of what it cached from the asynchronous schedule.
    write32(hc->op, OP_USBCMD, read32(hc->op, OP_USBCMD) | CMD_IAAD);
    wait_register(hc->op, OP_USBSTS, STS_IAA, STS_IAA, 100);
    write32(hc->op, OP_USBSTS, STS_IAA);
}

/** Points an idle queue head's overlay at a chain of transfer descriptors; the controller starts on them. */
static void submit(ehci_endpoint *ep, uint32_t first)
{
    volatile uint32_t *qh = queue_head(ep);

    // A halted queue head's next pointer may still lead to the rest of a failed transfer: end it first.
    qh[QH_NEXT] = LINK_END;
    qh[QH_ALT]  = LINK_END;
    __sync_synchronize();
    qh[QH_TOKEN] &= TOKEN_TOGGLE;
    __sync_synchronize();
    qh[QH_NEXT] = first;
}

/**
 * Leaves an endpoint's queue head idle, its transfers dropped, by taking it out of the schedule, so that the
 * controller forgets what it cached of them; the data toggle is kept, or set back to DATA0. After a timeout, a stall
 * or errors.
 */
static void reset_endpoint(ehci_endpoint *ep, bool keep_toggle)
{
    volatile uint32_t *qh = queue_head(ep);

    unlink(ep);
    qh[QH_NEXT]  = LINK_END;
    qh[QH_ALT]   = LINK_END;
    qh[QH_TOKEN] = keep_toggle ? qh[QH_TOKEN] & TOKEN_TOGGLE : 0;

    for(uint32_t i = 0; i < 3; i++) td(ep, i)[2] = 0;

    link(ep);
}

/** Takes an endpoint out of the listening list; with interrupts off, as the timer tick walks it. */
static void stop_listening(ehci_endpoint *ep)
{
    ehci_controller *hc    = ep->hc;
    uint64_t         flags = cpu_save_flags_and_disable();

    for(ehci_endpoint *volatile *e = &hc->listening; *e; e = &(*e)->next_listening)
        if(*e == ep)
        {
            *e = ep->next_listening;
            break;
        }

    ep->callback = NULL;
    cpu_restore_flags(flags);
}

static void iso_free(ehci_endpoint *ep);

static void endpoint_free(ehci_endpoint *ep)
{
    if(!ep) return;

    if(ep->iso)
    {
        iso_free(ep);
        return;
    }

    stop_listening(ep);
    unlink(ep);
    pmm_free(ep->page_physical, 1);
    pmm_free(ep->buffer_physical, (ep->buffer_size + PAGE_SIZE - 1) / PAGE_SIZE);
    kfree(ep);
}

/** A queue head for an endpoint, in its schedule, idle. */
static ehci_endpoint *endpoint_create(usb_device *d, uint8_t address, uint8_t type, uint16_t max_packet,
                                      uint8_t interval)
{
    ehci_controller *hc = of(d);
    ehci_endpoint   *ep = kzalloc(sizeof(*ep));

    if(!ep) return NULL;

    ep->hc          = hc;
    ep->device      = d;
    ep->address     = address;
    ep->type        = type;
    ep->interval    = interval;
    ep->max_packet  = max_packet;
    ep->periodic    = type == USB_ENDPOINT_INTERRUPT;
    ep->buffer_size = type == USB_ENDPOINT_BULK ? BULK_BYTES : PAGE_SIZE;
    ep->page        = dma_alloc(hc, 1, true, &ep->page_physical);
    ep->buffer      = dma_alloc(hc, ep->buffer_size / PAGE_SIZE, false, &ep->buffer_physical);

    if(!ep->page || !ep->buffer)
    {
        if(ep->page) pmm_free(ep->page_physical, 1);
        if(ep->buffer) pmm_free(ep->buffer_physical, ep->buffer_size / PAGE_SIZE);

        kfree(ep);
        return NULL;
    }

    volatile uint32_t *qh = queue_head(ep);

    qh[QH_CHARS] = characteristics(ep);
    qh[QH_CAPS]  = capabilities(ep);
    qh[QH_NEXT]  = LINK_END;
    qh[QH_ALT]   = LINK_END;
    link(ep);
    return ep;
}

/** Changes an endpoint's characteristics (its device's address, its packet size) out of the schedule. */
static void endpoint_update(ehci_endpoint *ep)
{
    unlink(ep);
    queue_head(ep)[QH_CHARS] = characteristics(ep);
    link(ep);
}

/** The index of an endpoint address in device_state. */
static uint32_t endpoint_index(uint8_t address) { return (address & 15) ? (address & 15) * 2u + (address >> 7) : 0; }

static ehci_endpoint *endpoint_of(usb_device *d, uint8_t address)
{
    device_state *s = d->host_data;

    return s && !d->gone ? s->endpoints[endpoint_index(address)] : NULL;
}

// ----- Transfers

/**
 * Waits for the transfer descriptors 0 to @p last of an endpoint: 0 when the last is done, -1 when one halted (a
 * stall, or errors), -2 after @p timeout milliseconds.
 */
static int wait_done(ehci_endpoint *ep, uint32_t last, uint32_t timeout)
{
    bool short_ends = ep->type == USB_ENDPOINT_BULK;

    uint64_t until = timer_ticks() + timeout;

    for(;;)
    {
        uint32_t token = td(ep, last)[2];

        if(!(token & TOKEN_ACTIVE)) return token & TOKEN_HALTED ? -1 : 0;

        // An earlier descriptor that halted ends the transfer, and so does one of a bulk transfer that ended with
        // bytes left, a short packet: the queue then stops at the idle descriptor.
        for(uint32_t i = 0; i < last; i++)
        {
            uint32_t earlier = td(ep, i)[2];

            if(earlier & TOKEN_HALTED) return -1;
            if(short_ends && !(earlier & TOKEN_ACTIVE) && (earlier >> 16 & 0x7FFF)) return 0;
        }

        if(queue_head(ep)[QH_TOKEN] & TOKEN_HALTED) return -1;
        if(ep->device->gone) return -1;
        if(timer_ticks() >= until) return -2;

        cpu_pause();
    }
}

static int control(usb_device *d, const usb_setup *setup, void *data, uint32_t timeout)
{
    ehci_endpoint *ep     = endpoint_of(d, 0);
    uint16_t       length = setup->length;

    if(!ep || length > PAGE_SIZE) return -1;

    bool     in     = setup->request_type & USB_TYPE_IN;
    uint32_t status = length ? TD_STATUS : TD_DATA;

    base_memcpy(ep->page + PAGE_SETUP, setup, sizeof(*setup));

    if(!in && length) base_memcpy(ep->buffer, data, length);

    // Setup, data (a short packet goes on to the status stage), status in the other direction.
    td_fill(ep, TD_SETUP, td_physical(ep, TD_DATA), LINK_END, TOKEN_SETUP, ep->page_physical + PAGE_SETUP, 8);

    if(length)
        td_fill(ep, TD_DATA, td_physical(ep, TD_STATUS), in ? td_physical(ep, TD_STATUS) : LINK_END,
                TOKEN_TOGGLE | (in ? TOKEN_IN : TOKEN_OUT), ep->buffer_physical, length);

    td_fill(ep, status, LINK_END, LINK_END, TOKEN_TOGGLE | TOKEN_IOC | (length && in ? TOKEN_OUT : TOKEN_IN), 0, 0);
    submit(ep, td_physical(ep, TD_SETUP));

    int result = wait_done(ep, status, timeout);

    if(result < 0)
    {
        reset_endpoint(ep, true);
        return -1;
    }

    int moved = length ? (int)(length - td_residual(ep, TD_DATA)) : 0;

    if(in && moved > 0) base_memcpy(data, ep->buffer, (size_t)moved);

    return moved;
}

static int transfer(usb_device *d, uint8_t address, void *data, uint32_t length, uint32_t timeout)
{
    ehci_endpoint *ep = endpoint_of(d, address);

    if(!ep || ep->callback || ep->iso || !(address & 15)) return -1;

    bool     in    = address & 0x80;
    uint32_t moved = 0;

    while(moved < length)
    {
        uint32_t part = length - moved < ep->buffer_size ? length - moved : ep->buffer_size;

        if(!in) base_memcpy(ep->buffer, (uint8_t *)data + moved, part);

        // A chain of descriptors, each of five pages at most, which the controller runs without a wait between
        // them. A short packet leads to the idle descriptor, which stops the queue: a terminated alternate pointer
        // would send the controller on to the next descriptor.
        uint32_t count = (part + TD_BYTES - 1) / TD_BYTES;

        td(ep, TD_IDLE)[0] = LINK_END;
        td(ep, TD_IDLE)[1] = LINK_END;
        td(ep, TD_IDLE)[2] = 0;

        for(uint32_t i = 0; i < count; i++)
        {
            bool     final = i == count - 1;
            uint32_t bytes = final ? part - i * TD_BYTES : TD_BYTES;

            td_fill(ep, TD_TRANSFER + i, final ? LINK_END : td_physical(ep, TD_TRANSFER + i + 1),
                    td_physical(ep, TD_IDLE), (final ? TOKEN_IOC : 0) | (in ? TOKEN_IN : TOKEN_OUT),
                    ep->buffer_physical + (uint64_t)i * TD_BYTES, bytes);
        }

        submit(ep, td_physical(ep, TD_TRANSFER));

        int result = wait_done(ep, TD_TRANSFER + count - 1, timeout);

        if(result < 0)
        {
            reset_endpoint(ep, true);
            return result;
        }

        // What the descriptors moved, up to the first that ended short.
        uint32_t got = 0;

        for(uint32_t i = 0; i < count; i++)
        {
            uint32_t bytes = i == count - 1 ? part - i * TD_BYTES : TD_BYTES;
            uint32_t left  = td_residual(ep, TD_TRANSFER + i);

            got += bytes - left;

            if(left) break;
        }

        if(in) base_memcpy((uint8_t *)data + moved, ep->buffer, got);

        moved += got;

        if(got < part) break;
    }

    return (int)moved;
}

static bool clear_halt(usb_device *d, uint8_t address)
{
    ehci_endpoint *ep = endpoint_of(d, address);

    if(!ep || ep->callback) return false;
    if(ep->iso) return true;  // Isochronous endpoints have no halt and no toggle.

    reset_endpoint(ep, false);

    if(address & 15)
    {
        usb_setup setup = {USB_TYPE_ENDPOINT, USB_REQUEST_CLEAR_FEATURE, 0, address, 0};

        control(d, &setup, NULL, USB_CONTROL_TIMEOUT);
    }

    return true;
}

static void listen_queue(ehci_endpoint *ep)
{
    td_fill(ep, TD_TRANSFER, LINK_END, LINK_END, TOKEN_IOC | TOKEN_IN, ep->buffer_physical, ep->length);
    submit(ep, td_physical(ep, TD_TRANSFER));
}

static bool listen(usb_device *d, uint8_t address, uint16_t length, usb_report_callback callback, void *context)
{
    ehci_endpoint *ep = endpoint_of(d, address);

    // A bulk endpoint's buffer takes a transfer of up to 20 KiB, what one transfer descriptor moves.
    if(!ep || ep->callback || ep->iso || !(address & 0x80) || !(address & 15) || !length || length > ep->buffer_size)
        return false;

    ehci_controller *hc    = ep->hc;
    uint64_t         flags = cpu_save_flags_and_disable();

    ep->length   = length;
    ep->context  = context;
    ep->callback = callback;
    listen_queue(ep);
    ep->next_listening = hc->listening;
    hc->listening      = ep;
    cpu_restore_flags(flags);
    return true;
}

/**
 * Stops listening to an endpoint: its transfer is taken back, the data toggle kept, and it is free for transfers
 * again.
 */
static void unlisten(usb_device *d, uint8_t address)
{
    ehci_endpoint *ep = endpoint_of(d, address);

    if(!ep || !ep->callback || ep->iso) return;

    stop_listening(ep);
    reset_endpoint(ep, true);
}

/** On each timer tick: the reports that came, and whether a port changed. */
static void queue_port_work(ehci_controller *hc);
static void iso_poll(ehci_controller *hc, ehci_endpoint *ep);

static void poll(uint64_t ticks)
{
    (void)ticks;

    for(uint32_t i = 0; i < controller_count; i++)
    {
        ehci_controller *hc = &controllers[i];

        if(!hc->running) continue;

        if(read32(hc->op, OP_USBSTS) & STS_PCD)
        {
            write32(hc->op, OP_USBSTS, STS_PCD);
            hc->ports_changed = true;
            queue_port_work(hc);
        }

        for(ehci_endpoint *ep = hc->listening, *next; ep; ep = next)
        {
            next = ep->next_listening;

            uint32_t token = td(ep, TD_TRANSFER)[2];

            if(token & TOKEN_ACTIVE) continue;

            // A halted endpoint (a stall, or a device that went away) is not listened to any more.
            if(token & TOKEN_HALTED)
            {
                stop_listening(ep);
                continue;
            }

            ep->callback(ep->context, ep->buffer, ep->length - td_residual(ep, TD_TRANSFER));

            if(ep->callback) listen_queue(ep);
        }

        for(uint32_t s = 0; s < MAX_STREAMS; s++)
        {
            ehci_endpoint *ep = hc->streams[s];

            if(ep && ep->iso) iso_poll(hc, ep);
        }
    }
}

// ----- Isochronous streams (D347)

static uint32_t *iso_td(const ehci_iso *iso, uint32_t i) { return (uint32_t *)(iso->tds + ISO_TD_BYTES * i); }

static uint32_t iso_td_physical(const ehci_iso *iso, uint32_t i)
{ return (uint32_t)iso->tds_physical + ISO_TD_BYTES * i; }

/** Where packet @p k of descriptor @p i is in the stream's buffer. */
static uint32_t iso_offset(const ehci_iso *iso, uint32_t i, uint32_t k)
{ return i * iso->region + k * iso->packet_size; }

/** The controller's frame number, made 64 bits long. */
static uint64_t iso_now(ehci_controller *hc, ehci_iso *iso)
{
    iso->frame = iso_frame_extend(iso->frame, read32(hc->op, OP_FRINDEX) >> 3 & 0x7FF, 11);
    return iso->frame;
}

/** Takes descriptor @p i out of the frame list's entry for @p frame, where it is ahead of the queue heads. */
static void iso_unlink(ehci_controller *hc, ehci_iso *iso, uint32_t i, uint64_t frame)
{
    uint32_t           physical = iso_td_physical(iso, i);
    volatile uint32_t *link     = &hc->frames[frame % FRAMES];

    while(!(*link & LINK_END) && (*link & LINK_TYPE) != LINK_QH && (*link & ~0x1FU) != physical)
        link = (volatile uint32_t *)phys_to_virt(*link & ~0x1FU);

    if(!(*link & LINK_END) && (*link & LINK_TYPE) != LINK_QH) *link = iso_td(iso, i)[0];
}

/** An isochronous endpoint: its descriptors, put in the frame list when they are queued. */
static ehci_endpoint *iso_create(usb_device *d, const usb_endpoint *e)
{
    ehci_controller *hc    = of(d);
    ehci_endpoint   *ep    = kzalloc(sizeof(*ep));
    ehci_iso        *iso   = kzalloc(sizeof(*iso));
    uint32_t         pages = USB_ISO_PACKETS_MAX * ISO_TD_BYTES / PAGE_SIZE;

    if(ep && iso) iso->tds = dma_alloc(hc, pages, true, &iso->tds_physical);

    // Full speed endpoints reach EHCI only behind a high speed hub, whose transaction translator splits them.
    if(!ep || !iso || !iso->tds || (d->speed != USB_SPEED_HIGH && !d->tt_hub))
    {
        if(iso && iso->tds) pmm_free(iso->tds_physical, pages);

        kfree(iso);
        kfree(ep);
        return NULL;
    }

    uint32_t interval = iso_interval(d->speed, e->interval);

    ep->hc         = hc;
    ep->device     = d;
    ep->address    = e->address;
    ep->type       = USB_ENDPOINT_ISOCHRONOUS;
    ep->interval   = e->interval;
    ep->max_packet = e->max_packet;
    ep->iso        = iso;
    iso->in        = e->address & 0x80;
    iso->split     = d->speed != USB_SPEED_HIGH;
    iso->per_td    = interval < 8 ? (uint8_t)(8 / interval) : 1;
    iso->step      = interval < 8 ? (uint8_t)interval : 0;
    iso->clock     = (iso_clock){0, interval < 8 ? 1 : interval / 8};
    return ep;
}

/** Takes an isochronous endpoint's descriptors out of the frame list and frees them, once the controller left them. */
static void iso_free(ehci_endpoint *ep)
{
    ehci_controller *hc    = ep->hc;
    ehci_iso        *iso   = ep->iso;
    uint64_t         flags = cpu_save_flags_and_disable();

    iso->running = false;

    for(uint32_t i = 0; i < MAX_STREAMS; i++)
        if(hc->streams[i] == ep) hc->streams[i] = NULL;

    for(; iso->queued; iso->queued--, iso->head = (uint16_t)((iso->head + 1) % (iso->packets / iso->per_td)))
        iso_unlink(hc, iso, iso->head, iso->frames[iso->head]);

    cpu_restore_flags(flags);

    if(hc->running) spin(2);

    pmm_free(iso->tds_physical, USB_ISO_PACKETS_MAX * ISO_TD_BYTES / PAGE_SIZE);

    if(iso->buffer) pmm_free(iso->buffer_physical, iso->buffer_pages);

    kfree(iso);
    kfree(ep);
}

/** Queues descriptor @p i of a stream, with the lengths its packets asked for, in the frame after the others'. */
static void iso_queue(ehci_endpoint *ep, uint16_t i)
{
    ehci_controller *hc    = ep->hc;
    ehci_iso        *iso   = ep->iso;
    usb_device      *d     = ep->device;
    uint32_t        *t     = iso_td(iso, i);
    uint64_t         frame = iso_schedule(&iso->clock, iso_now(hc, iso) + ISO_LEAD);

    if(iso->split)
        iso_sitd_fill(t, d->address, ep->address, iso->in, d->tt_hub->address, d->tt_port,
                      iso->buffer_physical + iso_offset(iso, i, 0), iso->lengths[i]);
    else
    {
        iso_itd_setup(t, d->address, ep->address, iso->in, ep->max_packet & 0x7FF,
                      (uint8_t)(1 + (ep->max_packet >> 11 & 3)), iso->buffer_physical + iso_offset(iso, i, 0));

        for(uint32_t k = 0; k < iso->per_td; k++)
            t[1 + k * iso->step] = iso_itd_transaction(k * iso->packet_size, iso->lengths[i * iso->per_td + k], false);
    }

    iso->frames[i] = frame;
    t[0]           = hc->frames[frame % FRAMES];
    __sync_synchronize();
    hc->frames[frame % FRAMES] = iso_td_physical(iso, i) | (iso->split ? LINK_SITD : 0);
    iso->queued++;
}

/**
 * Hands the packets of descriptor @p i to the stream's callback, each with its status and length in @p status and
 * @p lengths (NULL as it starts: fresh), then queues it again.
 */
static void iso_hand(ehci_endpoint *ep, uint16_t i, const int *status, const uint32_t *lengths)
{
    ehci_iso *iso = ep->iso;

    if(!iso->running) return;

    for(uint32_t k = 0; k < iso->per_td; k++)
    {
        uint32_t       n      = i * iso->per_td + k;
        usb_iso_packet packet = {iso->buffer + iso_offset(iso, i, k), lengths ? lengths[k] : 0,
                                 status ? status[k] : USB_ISO_FRESH};

        iso->callback(iso->context, &packet);
        iso->lengths[n] = iso->in ? iso->packet_size : packet.length;
    }

    iso_queue(ep, i);
}

/** On each tick: each descriptor whose frame has passed, in turn, out of the frame list, its packets handed over. */
static void iso_poll(ehci_controller *hc, ehci_endpoint *ep)
{
    ehci_iso *iso = ep->iso;
    uint64_t  now = iso_now(hc, iso);
    uint16_t  tds = (uint16_t)(iso->packets / iso->per_td);

    while(iso->queued && iso->frames[iso->head] < now)
    {
        uint16_t                 i = iso->head;
        const volatile uint32_t *v = iso_td(iso, i);
        uint32_t                 t[ISO_ITD_DWORDS];
        int                      status[8];
        uint32_t                 lengths[8];

        for(uint32_t w = 0; w < ISO_ITD_DWORDS; w++) t[w] = v[w];

        for(uint32_t k = 0; k < iso->per_td; k++)
        {
            uint32_t asked = iso->lengths[i * iso->per_td + k];
            bool     ok;

            // One still active was not reached: its frame came before it was queued.
            if(iso->split)
                ok = !(t[3] & ISO_SITD_ACTIVE) && iso_sitd_result(t, asked, &lengths[k]);
            else
                ok = !(t[1 + k * iso->step] & ISO_ITD_ACTIVE) && iso_itd_result(t[1 + k * iso->step], &lengths[k]);

            if(ok && !iso->in) lengths[k] = asked;

            status[k] = ok ? USB_ISO_OK : USB_ISO_ERROR;

            if(!ok) lengths[k] = 0;
        }

        iso_unlink(hc, iso, i, iso->frames[i]);
        iso->head = (uint16_t)((iso->head + 1) % tds);
        iso->queued--;
        iso_hand(ep, i, status, lengths);
    }
}

static bool iso_start(usb_device *d, const usb_iso_stream *stream)
{
    ehci_controller *hc  = of(d);
    ehci_endpoint   *ep  = endpoint_of(d, stream->endpoint);
    ehci_iso        *iso = ep ? ep->iso : NULL;

    if(!iso) return false;

    // As many packets as asked, in whole descriptors, within the frame list's 1024 frames.
    uint32_t packets = (stream->packets + iso->per_td - 1u) / iso->per_td * iso->per_td;
    uint32_t most    = iso->split ? 1023u : (ep->max_packet & 0x7FFu) * (1u + (ep->max_packet >> 11 & 3));

    if(stream->packet_size > most || packets > USB_ISO_PACKETS_MAX ||
       packets / iso->per_td * iso->clock.interval > FRAMES - 4 * ISO_LEAD)
        return false;

    uint64_t flags = cpu_save_flags_and_disable();
    bool     fits  = iso->buffer && iso->packets == packets && iso->packet_size == stream->packet_size;
    bool     ok    = fits || !iso->queued;

    if(ok && !fits)
    {
        uint32_t region = iso->per_td * stream->packet_size;

        if(!iso->split) region = (region + PAGE_SIZE - 1) / PAGE_SIZE * PAGE_SIZE;

        if(iso->buffer) pmm_free(iso->buffer_physical, iso->buffer_pages);

        iso->region       = region;
        iso->buffer_pages = (packets / iso->per_td * region + PAGE_SIZE - 1) / PAGE_SIZE;
        iso->buffer       = dma_alloc(hc, iso->buffer_pages, false, &iso->buffer_physical);
        iso->packets      = iso->buffer ? (uint16_t)packets : 0;
        iso->packet_size  = stream->packet_size;
        iso->head         = 0;
        ok                = iso->buffer != NULL;
    }

    bool listed = false;

    for(uint32_t i = 0; i < MAX_STREAMS && ok; i++) listed |= hc->streams[i] == ep;

    for(uint32_t i = 0; i < MAX_STREAMS && ok && !listed; i++)
        if(!hc->streams[i])
        {
            hc->streams[i] = ep;
            listed         = true;
        }

    if(ok && listed)
    {
        uint16_t tds = (uint16_t)(iso->packets / iso->per_td);

        iso->callback = stream->callback;
        iso->context  = stream->context;
        iso->running  = true;

        for(uint16_t n = iso->queued; n < tds; n++)
            iso_hand(ep, (uint16_t)((iso->head + iso->queued) % tds), NULL, NULL);
    }

    cpu_restore_flags(flags);
    return ok && listed;
}

/** Stops a stream, of a device that may be going away already. */
static void iso_stop(usb_device *d, uint8_t address)
{
    device_state  *s     = d->host_data;
    ehci_endpoint *ep    = s ? s->endpoints[endpoint_index(address)] : NULL;
    uint64_t       flags = cpu_save_flags_and_disable();

    if(ep && ep->iso) ep->iso->running = false;

    cpu_restore_flags(flags);
}

// ----- Devices

static bool set_max_packet0(usb_device *d, uint16_t max_packet)
{
    ehci_endpoint *ep = endpoint_of(d, 0);

    if(!ep) return false;

    ep->max_packet = max_packet;
    endpoint_update(ep);
    return true;
}

/** Nothing to tell the controller: queue heads name a translating hub by its address and port. */
static bool set_hub(usb_device *d)
{
    (void)d;
    return true;
}

static bool configure_endpoint(usb_device *d, const usb_endpoint *e)
{
    device_state *s = d->host_data;

    if(!s || d->gone || !(e->address & 15) || e->type == USB_ENDPOINT_CONTROL) return false;

    uint32_t index = endpoint_index(e->address);

    endpoint_free(s->endpoints[index]);
    s->endpoints[index] = e->type == USB_ENDPOINT_ISOCHRONOUS
                              ? iso_create(d, e)
                              : endpoint_create(d, e->address, e->type, e->max_packet, e->interval);

    if(!s->endpoints[index]) klog("ehci", "%s: endpoint %02x cannot be set up", d->name, e->address);

    return s->endpoints[index] != NULL;
}

static void remove_device(usb_device *d)
{
    ehci_controller *hc = of(d);
    device_state    *s  = d->host_data;

    if(!s) return;

    for(int i = 0; i < 32; i++) endpoint_free(s->endpoints[i]);

    if(d->address) hc->addresses[d->address] = false;

    kfree(s);
    d->host_data = NULL;
}

/** Endpoint 0 at the default address, then SET_ADDRESS. */
static bool add_device(usb_device *d)
{
    ehci_controller *hc      = of(d);
    uint8_t          address = 0;

    for(uint8_t a = 1; a < 128 && !address; a++)
        if(!hc->addresses[a]) address = a;

    device_state *s = address ? kzalloc(sizeof(*s)) : NULL;

    if(!s) return false;

    d->host_data = s;
    d->address   = 0;

    ehci_endpoint *ep0 = endpoint_create(d, 0, USB_ENDPOINT_CONTROL, d->speed == USB_SPEED_HIGH ? 64 : 8, 0);

    s->endpoints[0] = ep0;

    usb_setup setup = {0, USB_REQUEST_SET_ADDRESS, address, 0, 0};

    if(!ep0 || control(d, &setup, NULL, USB_CONTROL_TIMEOUT) < 0)
    {
        klog("ehci", "%s: set address failed", d->name);
        remove_device(d);
        return false;
    }

    spin(2);  // SET_ADDRESS recovery.
    hc->addresses[address] = true;
    d->address             = address;
    endpoint_update(ep0);
    return true;
}

// ----- Ports

/** Gives a port with a full or low speed device to the companion controller, whose driver then sees it connect. */
static void release_port(ehci_controller *hc, uint32_t port, const char *speed)
{
    port_write(hc, port, PORT_OWNER, 0);

    if(hc->companions)
        klog("ehci", "%s: port %u: %s speed device, handed to a companion controller", hc->host.name, port, speed);
    else
        klog("ehci", "%s: port %u: %s speed device, released, but the controller has no companions", hc->host.name,
             port, speed);
}

/**
 * Resets a port and says whether a high speed device is there, enabled. A low speed device (the line idles in the K
 * state) is handed over before the reset, a full speed one (the port is not enabled after it) after.
 */
static bool reset_port(ehci_controller *hc, uint32_t port)
{
    uint32_t status = port_read(hc, port);

    if(!(status & PORT_CCS) || status & PORT_OWNER) return false;

    if((status & PORT_LINE) == PORT_LINE_K)
    {
        release_port(hc, port, "low");
        return false;
    }

    port_write(hc, port, PORT_PR, PORT_PE);
    timer_sleep(50);
    port_write(hc, port, 0, PORT_PR);

    if(!wait_register(hc->op, OP_PORTSC + 4 * (port - 1), PORT_PR, 0, 10)) return false;

    spin(USB_RESET_RECOVERY);  // The port enables itself within 2 ms; then reset recovery, the device at address 0.

    status = port_read(hc, port);
    port_write(hc, port, status & PORT_W1C, 0);

    if(!(status & PORT_CCS)) return false;

    if(!(status & PORT_PE))
    {
        release_port(hc, port, "full");
        return false;
    }

    return true;
}

static void root_port_changed(ehci_controller *hc, uint32_t port)
{
    uint32_t status = port_read(hc, port);

    port_write(hc, port, status & PORT_W1C, 0);

    // Gone, or replaced by another device since the last look.
    if(hc->roots[port] && (!(status & PORT_CCS) || status & (PORT_OWNER | PORT_CSC)))
    {
        klog("usb", "%s disconnected", hc->roots[port]->name);
        usb_remove(hc->roots[port]);
        hc->roots[port] = NULL;
    }

    if(!(status & PORT_CCS) || status & PORT_OWNER || !(status & PORT_CSC)) return;

    timer_sleep(100);  // The connection settles.

    if(reset_port(hc, port)) hc->roots[port] = usb_enumerate(&hc->host, NULL, (uint8_t)port, USB_SPEED_HIGH);
}

static void port_work(void *argument)
{
    ehci_controller *hc = argument;

    hc->port_work_queued = false;

    // Called inside itself (a reset waits, and waits run work): the outer call sees the new changes.
    if(hc->in_port_work) return;

    hc->in_port_work = true;

    while(hc->ports_changed)
    {
        hc->ports_changed = false;

        for(uint32_t port = 1; port <= hc->ports; port++)
            if(port_read(hc, port) & PORT_W1C) root_port_changed(hc, port);
    }

    hc->in_port_work = false;
}

static void queue_port_work(ehci_controller *hc)
{
    if(hc->port_work_queued || !hc->ready) return;

    hc->port_work_queued = work_defer(port_work, hc);
}

// ----- Controllers

/** Takes the controller from the firmware through the USB Legacy Support capability in its PCI configuration. */
static void take_from_firmware(ehci_controller *hc, uint32_t hccparams)
{
    uint32_t offset = hccparams >> 8 & 0xFF;

    for(int guard = 0; offset >= 0x40 && guard < 16; guard++)
    {
        uint32_t value = pci_read32(hc->pci, (uint16_t)offset);

        if((value & 0xFF) == 1)
        {
            pci_write32(hc->pci, (uint16_t)offset, value | LEGSUP_OS);

            uint64_t until = timer_ticks() + 1000;

            while(pci_read32(hc->pci, (uint16_t)offset) & LEGSUP_BIOS && timer_ticks() < until) cpu_pause();

            if(pci_read32(hc->pci, (uint16_t)offset) & LEGSUP_BIOS)
                klog("ehci", "the firmware does not let go of the controller");

            // No more SMIs for USB; their statuses cleared.
            pci_write32(hc->pci, (uint16_t)(offset + 4), 0xE0000000U);
        }

        offset = value >> 8 & 0xFF;
    }
}

static const usb_host_ops ops = {.add_device         = add_device,
                                 .remove_device      = remove_device,
                                 .set_max_packet0    = set_max_packet0,
                                 .set_hub            = set_hub,
                                 .control            = control,
                                 .configure_endpoint = configure_endpoint,
                                 .transfer           = transfer,
                                 .clear_halt         = clear_halt,
                                 .listen             = listen,
                                 .unlisten           = unlisten,
                                 .iso_start          = iso_start,
                                 .iso_stop           = iso_stop};

/** A queue head that does nothing (halted, with no transfers), for the head of a schedule. */
static void idle_queue_head(volatile uint32_t *qh, uint32_t link, uint32_t chars, uint32_t caps)
{
    qh[QH_LINK]  = link;
    qh[QH_CHARS] = chars | EPS_HIGH << 12 | 64U << 16;
    qh[QH_CAPS]  = caps | CAPS_MULT_1;
    qh[QH_NEXT]  = LINK_END;
    qh[QH_ALT]   = LINK_END;
    qh[QH_TOKEN] = TOKEN_HALTED;
}

static bool start_controller(ehci_controller *hc)
{
    uint32_t params  = read32(hc->cap, CAP_HCSPARAMS);
    uint32_t cparams = read32(hc->cap, CAP_HCCPARAMS);

    hc->ports      = params & 15;
    hc->companions = params >> 12 & 15;
    hc->ac64       = cparams & 1;
    hc->op         = hc->cap + (read32(hc->cap, CAP_LENGTH) & 0xFF);

    if(hc->ports > MAX_PORTS) hc->ports = MAX_PORTS;

    take_from_firmware(hc, cparams);

    // Stop and reset.
    write32(hc->op, OP_USBCMD, read32(hc->op, OP_USBCMD) & ~CMD_RUN);

    if(!wait_register(hc->op, OP_USBSTS, STS_HALTED, STS_HALTED, 100)) return false;

    write32(hc->op, OP_USBCMD, CMD_RESET);

    if(!wait_register(hc->op, OP_USBCMD, CMD_RESET, 0, 1000)) return false;

    // The frame list, every frame reaching the periodic schedule's head; the asynchronous schedule's head, alone.
    uint64_t frames_physical;

    hc->frames = dma_alloc(hc, 1, true, &frames_physical);

    uint8_t *heads = dma_alloc(hc, 1, true, &hc->heads_physical);

    if(!hc->frames || !heads) return false;

    hc->async_head    = (volatile uint32_t *)heads;
    hc->periodic_head = (volatile uint32_t *)(heads + 128);

    uint32_t async_physical = (uint32_t)hc->heads_physical, periodic_physical = async_physical + 128;

    idle_queue_head(hc->async_head, async_physical | LINK_QH, CHARS_HEAD, 0);
    idle_queue_head(hc->periodic_head, LINK_END, 0, 0x01);

    for(uint32_t i = 0; i < FRAMES; i++) hc->frames[i] = periodic_physical | LINK_QH;

    if(hc->ac64) write32(hc->op, OP_SEGMENT, 0);  // The data structures are below 4 GiB.

    write32(hc->op, OP_USBINTR, 0);  // Polled on the timer tick.
    write32(hc->op, OP_PERIODIC, (uint32_t)frames_physical);
    write32(hc->op, OP_ASYNC, async_physical);
    write32(hc->op, OP_USBCMD, CMD_ITC_8 | CMD_ASYNC | CMD_PERIODIC | CMD_RUN);

    if(!wait_register(hc->op, OP_USBSTS, STS_HALTED, 0, 100)) return false;

    // Every port to EHCI; the companions get back those with slower devices.
    write32(hc->op, OP_CONFIGFLAG, 1);
    hc->running = true;
    return true;
}

static void init_controller(const pci_device *pci)
{
    if(controller_count == MAX_CONTROLLERS) return;

    ehci_controller *hc = &controllers[controller_count];
    pci_bar          bar;

    if(!pci_read_bar(pci, 0, &bar) || bar.io) return;

    hc->pci       = pci;
    hc->host.ops  = &ops;
    hc->host.data = hc;
    base_snprintf(hc->host.name, sizeof(hc->host.name), "ehci%u", controller_count);
    pci_enable(pci);
    hc->cap = vmm_map_device(bar.address, bar.size, VMM_WRITE | VMM_UNCACHED);

    if(!hc->cap) return;

    controller_count++;

    if(!start_controller(hc))
    {
        klog("ehci", "controller %02x:%02x.%u does not start", pci->bus, pci->device, pci->function);
        return;
    }

    uint32_t version = read32(hc->cap, CAP_LENGTH) >> 16;

    klog("ehci", "controller %02x:%02x.%u, EHCI %x.%02x, %u ports, %u companions, %s addressing, polled", pci->bus,
         pci->device, pci->function, version >> 8, version & 0xFF, hc->ports, hc->companions, hc->ac64 ? "64" : "32");

    if(read32(hc->cap, CAP_HCSPARAMS) & PARAMS_PPC)
        for(uint32_t port = 1; port <= hc->ports; port++) port_write(hc, port, PORT_PP, 0);

    timer_sleep(100);

    // What is connected already.
    for(uint32_t port = 1; port <= hc->ports; port++)
    {
        port_write(hc, port, port_read(hc, port) & PORT_W1C, 0);

        if(reset_port(hc, port)) hc->roots[port] = usb_enumerate(&hc->host, NULL, (uint8_t)port, USB_SPEED_HIGH);
    }

    // The changes the scan made, and any since.
    hc->ready         = true;
    hc->ports_changed = true;
    queue_port_work(hc);
}

void ehci_init(void)
{
    const pci_device *pci;

    if(pci_find_class(0x0C, 0x03, 0x20, 0)) timer_on_tick(poll);

    for(uint32_t i = 0; (pci = pci_find_class(0x0C, 0x03, 0x20, i)); i++) init_controller(pci);
}