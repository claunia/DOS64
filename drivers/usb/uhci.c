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
 * @file uhci.c
 * @brief The UHCI (USB 1.1) host controller driver.
 *
 * A queue head per endpoint, hanging from skeleton queue heads: one per interrupt interval (1 to 128 frames), whose
 * chain the 1024 entries of the frame list enter at the longest interval that divides the frame number, then the
 * control and the bulk skeletons. A transfer is a chain of transfer descriptors, one per packet, walked depth first,
 * with the data toggles kept by the driver. Everything is polled on the timer tick: transfers wait until their queue
 * head's element pointer ends or stops at an inactive descriptor (an error, or a short packet), and the root ports'
 * change bits are read on each tick, as UHCI has no interrupt for them.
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
#include "iso.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "uhci.h"

#define MAX_CONTROLLERS 8
#define MAX_PORTS       8
#define MAX_LISTENERS   32
#define MAX_STREAMS     8  ///< Isochronous streams a controller runs at once.
#define ISO_LEAD        2  ///< Frames ahead of the current one that a stream that starts or fell behind is queued at.
#define FRAMES          1024
#define POOL_PAGES      16  ///< Queue heads and transfer descriptors, 16 bytes each.
#define POOL_CELLS      (POOL_PAGES * PAGE_SIZE / 16)
#define BULK_BYTES      0x4000  ///< What one chain of descriptors moves.
#define CONTROL_BYTES   0x2000  ///< The setup packet, then at most a page of data.
#define LOW_4G          0x100000000ULL

// Registers, in I/O space.
#define REG_COMMAND    0x00
#define REG_STATUS     0x02
#define REG_INTERRUPTS 0x04
#define REG_FRAME      0x06
#define REG_FRAME_BASE 0x08
#define REG_SOF        0x0C
#define REG_PORT       0x10  ///< And 2 more for each port after the first.

#define CMD_RUN        (1U << 0)
#define CMD_HCRESET    (1U << 1)
#define CMD_GRESET     (1U << 2)
#define CMD_CONFIGURED (1U << 6)
#define CMD_MAX64      (1U << 7)  ///< 64-byte packets for full speed bandwidth reclamation.

#define STS_INTERRUPT (1U << 0)
#define STS_ERROR     (1U << 1)
#define STS_RESUME    (1U << 2)
#define STS_SYSTEM    (1U << 3)  ///< Host system error: a PCI problem.
#define STS_PROCESS   (1U << 4)  ///< The controller found a schedule it cannot follow.
#define STS_HALTED    (1U << 5)
#define STS_ALL       0x3FU

#define START_MS 250  ///< How long a controller set running has to count its first frame.

#define LEGSUP          0xC0     ///< PCI configuration: legacy support (keyboard emulation, SMIs).
#define LEGSUP_RWC_ONLY 0x8F00U  ///< Clears its status bits and every enable.

// Port status and control. CSC and PEC are cleared by writing them; RD is not to be written back.
#define PORT_CCS     (1U << 0)
#define PORT_CSC     (1U << 1)
#define PORT_PE      (1U << 2)
#define PORT_PEC     (1U << 3)
#define PORT_RD      (1U << 6)
#define PORT_PRESENT (1U << 7)  ///< Always reads 1 on a port that exists.
#define PORT_LSDA    (1U << 8)
#define PORT_PR      (1U << 9)
#define PORT_CHANGES (PORT_CSC | PORT_PEC)

// Link pointers.
#define LINK_TERMINATE 1U
#define LINK_QH        2U
#define LINK_DEPTH     4U  ///< A descriptor's next one in the same frame, before the next queue head.
#define LINK_ADDRESS   0xFFFFFFF0U

// Transfer descriptors: control and status.
#define TD_ACTUAL       0x7FFU  ///< Bytes moved minus one, 0x7FF for none.
#define TD_BITSTUFF     (1U << 17)
#define TD_TIMEOUT      (1U << 18)  ///< Or a CRC error.
#define TD_NAK          (1U << 19)
#define TD_BABBLE       (1U << 20)
#define TD_BUFFER_ERROR (1U << 21)
#define TD_STALLED      (1U << 22)
#define TD_ACTIVE       (1U << 23)
#define TD_LOW_SPEED    (1U << 26)
#define TD_ERRORS_3     (3U << 27)  ///< Three tries before an error stops the queue.
#define TD_SHORT        (1U << 29)  ///< Short packet detection: a short IN stops the queue.
#define TD_FAILED       (TD_BITSTUFF | TD_TIMEOUT | TD_BABBLE | TD_BUFFER_ERROR | TD_STALLED)

// Transfer descriptors: token.
#define PID_SETUP 0x2DU
#define PID_IN    0x69U
#define PID_OUT   0xE1U

#define TREE_LEVELS  8  ///< Interrupt queues polled every 1, 2, 4, ... 128 frames.
#define SKEL_CONTROL TREE_LEVELS
#define SKEL_BULK    (TREE_LEVELS + 1)
#define SKELETONS    (TREE_LEVELS + 2)

#define RESULT_DONE    0  ///< Every descriptor completed.
#define RESULT_STOPPED 1  ///< The queue stopped at an inactive descriptor: an error or a short packet.
#define RESULT_TIMEOUT 2

typedef struct
{
    volatile uint32_t head, element, unused[2];
} uhci_qh;

typedef struct
{
    volatile uint32_t link, status, token, buffer;
} uhci_td;

/**
 * An isochronous endpoint's stream (D347): a TD for each packet, put in the frame list's entry for its frame, ahead of
 * the skeleton queue heads, and taken out of it once that frame has passed.
 */
typedef struct
{
    usb_iso_callback callback;
    void            *context;
    volatile bool    running;
    bool             in;
    uint16_t         packets;
    uint32_t         packet_size;
    uint8_t         *buffer;  ///< Each packet's, one after the other.
    uint64_t         buffer_physical;
    uint32_t         buffer_pages;
    uhci_td         *tds[USB_ISO_PACKETS_MAX];
    uint64_t         frames[USB_ISO_PACKETS_MAX];  ///< The frame each packet queued is in.
    uint16_t         head, queued;                 ///< The oldest packet queued, and how many are.
    iso_clock        clock;
    uint64_t         frame;  ///< The controller's frame number, made 64 bits long.
} uhci_iso;

typedef struct
{
    bool     used;
    uint8_t  type;      ///< USB_ENDPOINT_*.
    uint8_t  skeleton;  ///< The skeleton queue head it follows.
    uint8_t  toggle;    ///< The data toggle of its next packet.
    uint16_t max_packet;
    uhci_qh *qh;

    // The chain of the transfer under way.
    uhci_td *first;
    uint32_t count;

    // Its bounce buffer.
    uint8_t *buffer;
    uint64_t buffer_physical;
    uint32_t buffer_size;

    // Listening: each report goes to the callback, and the descriptor is made active again.
    usb_device         *device;
    uint8_t             address;
    usb_report_callback callback;
    void               *context;
    uint16_t            length;
    uint8_t             errors;

    uhci_iso *iso;  ///< An isochronous endpoint's stream.
} endpoint;

typedef struct
{
    endpoint endpoints[32];  ///< By endpoint number, twice, the odd ones IN: control is 0.
} device_state;

typedef struct
{
    usb_host          host;
    const pci_device *pci;
    uint16_t          io;
    uint32_t          ports;
    bool              running;
    bool              failed;  ///< A schedule or system error was logged.

    uint32_t *frames;
    uint64_t  frames_physical;
    uint8_t  *pool;
    uint64_t  pool_physical;
    uint64_t  pool_used[POOL_CELLS / 64];
    uhci_qh  *skeletons[SKELETONS];
    uint32_t  addresses[4];  ///< USB addresses in use, a bit each; 0 is the default one.

    endpoint *volatile listeners[MAX_LISTENERS];
    endpoint *volatile streams[MAX_STREAMS];  ///< Isochronous endpoints, looked at on each tick.

    usb_device *roots[MAX_PORTS + 1];

    usb_port_retry    retries[MAX_PORTS + 1];
    volatile uint32_t port_changes;  ///< Ports with a change to look at, a bit each.
    volatile bool     port_work_queued;
    bool              ready;         ///< The first scan of the ports is done: changes are looked at as they come.
    bool              in_port_work;  ///< Waits run pending work: the port work must not run inside itself.
} uhci_controller;

static uhci_controller controllers[MAX_CONTROLLERS];
static uint32_t        controller_count;

static uhci_controller *of(const usb_device *d) { return d->host->data; }

// ----- Registers and waits

static uint16_t read16(uhci_controller *hc, uint32_t reg) { return inw((uint16_t)(hc->io + reg)); }

static void write16(uhci_controller *hc, uint32_t reg, uint16_t value) { outw((uint16_t)(hc->io + reg), value); }

static uint16_t port_read(uhci_controller *hc, uint32_t port) { return read16(hc, REG_PORT + 2 * (port - 1)); }

/** Sets and clears bits of a port's control, clearing the change bits in @p clear and leaving the others. */
static void port_change(uhci_controller *hc, uint32_t port, uint16_t set, uint16_t clear)
{
    uint16_t value = port_read(hc, port) & ~(PORT_CHANGES | PORT_RD);

    value = (uint16_t)((value & ~clear) | set | (clear & PORT_CHANGES));
    write16(hc, REG_PORT + 2 * (port - 1), value);
}

/** Waits without running deferred work, so that nothing else talks to the bus meanwhile. */
static void delay(uint32_t milliseconds)
{
    uint64_t until = timer_ticks() + milliseconds + 1;

    while(timer_ticks() < until) cpu_pause();
}

/** Waits until the controller has started @p frames new frames, so that it no longer looks at what was unlinked. */
static void wait_frames(uhci_controller *hc, uint16_t frames)
{
    uint16_t start = read16(hc, REG_FRAME) & 0x7FF;
    uint64_t until = timer_ticks() + frames + 10;

    while((uint16_t)(((read16(hc, REG_FRAME) & 0x7FF) - start) & 0x7FF) < frames && timer_ticks() < until) cpu_pause();
}

// ----- Memory the controller reads and writes

static void *dma_alloc(uint64_t pages, uint64_t *physical)
{
    uint64_t page = pmm_alloc_constrained(pages, PAGE_SIZE, LOW_4G);

    if(!page) return NULL;

    void *memory = phys_to_virt(page);

    base_memset(memory, 0, pages * PAGE_SIZE);
    *physical = page;
    return memory;
}

static uint32_t physical_of(uhci_controller *hc, const volatile void *cell)
{ return (uint32_t)(hc->pool_physical + (uint64_t)((const volatile uint8_t *)cell - hc->pool)); }

static void *cell_at(uhci_controller *hc, uint32_t link)
{ return hc->pool + ((link & LINK_ADDRESS) - hc->pool_physical); }

/** A zeroed 16-byte cell of the pool, for a queue head or a transfer descriptor. */
static void *cell_alloc(uhci_controller *hc)
{
    uint64_t flags = cpu_save_flags_and_disable();
    void    *cell  = NULL;

    for(uint32_t i = 0; i < POOL_CELLS / 64 && !cell; i++)
        if(~hc->pool_used[i])
        {
            uint32_t bit = (uint32_t)__builtin_ctzll(~hc->pool_used[i]);

            hc->pool_used[i] |= 1ULL << bit;
            cell = hc->pool + (i * 64 + bit) * 16;
            base_memset(cell, 0, 16);
        }

    cpu_restore_flags(flags);
    return cell;
}

static void cell_free(uhci_controller *hc, volatile void *cell)
{
    uint32_t index = (uint32_t)((const volatile uint8_t *)cell - hc->pool) / 16;
    uint64_t flags = cpu_save_flags_and_disable();

    hc->pool_used[index / 64] &= ~(1ULL << (index % 64));
    cpu_restore_flags(flags);
}

// ----- Transfer descriptors

/** A descriptor's token: its packet's PID, device, endpoint, toggle and length (0x7FF for none). */
static uint32_t td_token(const usb_device *d, uint8_t address, uint32_t pid, uint32_t toggle, uint32_t length)
{
    return pid | (uint32_t)d->address << 8 | (uint32_t)(address & 15) << 15 | toggle << 19 |
           ((length - 1) & 0x7FF) << 21;
}

static uint32_t td_status(const usb_device *d, bool short_stops)
{
    return TD_ACTIVE | TD_ERRORS_3 | TD_ACTUAL | (d->speed == USB_SPEED_LOW ? TD_LOW_SPEED : 0) |
           (short_stops ? TD_SHORT : 0);
}

/** The bytes a completed descriptor moved. */
static uint32_t td_moved(const uhci_td *t) { return ((t->status & TD_ACTUAL) + 1) & TD_ACTUAL; }

/** The bytes a descriptor asked for. */
static uint32_t td_length(const uhci_td *t) { return ((t->token >> 21) + 1) & 0x7FF; }

static void free_chain(uhci_controller *hc, endpoint *ep)
{
    uhci_td *t = ep->first;

    for(uint32_t i = 0; i < ep->count; i++)
    {
        uhci_td *next = i + 1 < ep->count ? cell_at(hc, t->link) : NULL;

        cell_free(hc, t);
        t = next;
    }

    ep->first = NULL;
    ep->count = 0;
}

/**
 * Builds a chain of @p count descriptors for an endpoint, linked depth first, the last one ending the queue. Their
 * tokens and buffers are the caller's; they are not given to the controller yet.
 */
static bool build_chain(uhci_controller *hc, endpoint *ep, uint32_t count)
{
    uhci_td *previous = NULL;

    ep->first = NULL;
    ep->count = 0;

    for(uint32_t i = 0; i < count; i++)
    {
        uhci_td *t = cell_alloc(hc);

        if(!t)
        {
            free_chain(hc, ep);
            return false;
        }

        t->link = LINK_TERMINATE;

        if(previous)
            previous->link = physical_of(hc, t) | LINK_DEPTH;
        else
            ep->first = t;

        previous = t;
        ep->count++;
    }

    return true;
}

/** Gives the chain to the controller: the queue head's element points at it. */
static void start_chain(uhci_controller *hc, endpoint *ep)
{
    __sync_synchronize();
    ep->qh->element = physical_of(hc, ep->first);
}

/**
 * Waits until the queue head is done with the chain: its element pointer ends it, or stops at a descriptor that the
 * controller made inactive with an error or a short packet (the element pointer then stays there).
 */
static int wait_chain(endpoint *ep, uhci_controller *hc, uint64_t until)
{
    for(;;)
    {
        uint32_t element = ep->qh->element;

        if(element & LINK_TERMINATE) return RESULT_DONE;

        uhci_td *t      = cell_at(hc, element);
        uint32_t status = t->status;

        // An inactive descriptor that completed whole is one the element pointer is about to leave.
        if(!(status & TD_ACTIVE) && (status & TD_FAILED || ((t->token & 0xFF) == PID_IN && td_moved(t) < td_length(t))))
            return RESULT_STOPPED;

        if(timer_ticks() >= until) return RESULT_TIMEOUT;

        cpu_pause();
    }
}

/**
 * Takes the chain back from the queue head. After an error, a short packet or a timeout descriptors may still be
 * active: they are made inactive, and the controller is given time to leave them, before they are freed.
 */
static void take_back(uhci_controller *hc, endpoint *ep)
{
    if(!(ep->qh->element & LINK_TERMINATE))
    {
        uhci_td *t = ep->first;

        for(uint32_t i = 0; i < ep->count; i++, t = i < ep->count ? cell_at(hc, t->link) : t) t->status &= ~TD_ACTIVE;

        wait_frames(hc, 2);
        ep->qh->element = LINK_TERMINATE;
        wait_frames(hc, 1);
    }

    free_chain(hc, ep);
}

/**
 * Reads a chain the controller is done with: the bytes the descriptors from @p data_first to @p data_last moved, and
 * whether one failed (TD_STALLED or another error bit). @p completed counts those that completed, for the toggle.
 */
static uint32_t read_chain(uhci_controller *hc, endpoint *ep, uint32_t data_first, uint32_t data_last, uint32_t *moved,
                           uint32_t *completed)
{
    uhci_td *t     = ep->first;
    uint32_t error = 0;

    *moved     = 0;
    *completed = 0;

    for(uint32_t i = 0; i < ep->count; i++, t = i < ep->count ? cell_at(hc, t->link) : t)
    {
        uint32_t status = t->status;

        if(status & TD_ACTIVE) continue;

        if(status & TD_FAILED)
        {
            if(!error) error = status & TD_FAILED;

            continue;
        }

        (*completed)++;

        if(i >= data_first && i <= data_last) *moved += td_moved(t);
    }

    return error;
}

// ----- Queue heads

static uint32_t endpoint_index(uint8_t address) { return (address & 15) * 2 + (address & 0x80 ? 1 : 0); }

/** Puts an endpoint's queue head right after its skeleton. */
static void link_qh(uhci_controller *hc, endpoint *ep)
{
    uhci_qh *skeleton = hc->skeletons[ep->skeleton];

    ep->qh->head = skeleton->head;
    __sync_synchronize();
    skeleton->head = physical_of(hc, ep->qh) | LINK_QH;
}

/** Takes an endpoint's queue head out of the schedule, and waits until the controller can no longer be at it. */
static void unlink_qh(uhci_controller *hc, endpoint *ep)
{
    uint32_t physical = physical_of(hc, ep->qh);
    uhci_qh *previous = hc->skeletons[ep->skeleton];

    // Every queue head after the skeleton, down to the end of the bulk queues, is on this chain.
    while(!(previous->head & LINK_TERMINATE) && (previous->head & LINK_ADDRESS) != physical)
        previous = cell_at(hc, previous->head);

    if((previous->head & LINK_ADDRESS) == physical) previous->head = ep->qh->head;

    wait_frames(hc, 2);
}

static void stop_listening(uhci_controller *hc, endpoint *ep)
{
    uint64_t flags = cpu_save_flags_and_disable();

    for(uint32_t i = 0; i < MAX_LISTENERS; i++)
        if(hc->listeners[i] == ep) hc->listeners[i] = NULL;

    ep->callback = NULL;
    cpu_restore_flags(flags);
}

static void close_iso(uhci_controller *hc, endpoint *ep);

static void close_endpoint(uhci_controller *hc, endpoint *ep)
{
    if(!ep->used) return;

    stop_listening(hc, ep);

    if(ep->iso)
    {
        close_iso(hc, ep);
        return;
    }
    unlink_qh(hc, ep);
    ep->qh->element = LINK_TERMINATE;
    free_chain(hc, ep);
    cell_free(hc, ep->qh);

    if(ep->buffer) pmm_free(ep->buffer_physical, ep->buffer_size / PAGE_SIZE);

    base_memset(ep, 0, sizeof(*ep));
}

// ----- Isochronous streams (D347)

/** The controller's frame number, made 64 bits long. */
static uint64_t iso_now(uhci_controller *hc, uhci_iso *iso)
{
    iso->frame = iso_frame_extend(iso->frame, read16(hc, REG_FRAME) & 0x7FF, 11);
    return iso->frame;
}

/** Takes TD @p t out of the frame list's entry for @p frame, where it is ahead of the skeletons or after other TDs. */
static void iso_unlink(uhci_controller *hc, uhci_td *t, uint64_t frame)
{
    uint32_t           physical = physical_of(hc, t);
    volatile uint32_t *link     = &hc->frames[frame % FRAMES];

    while(!(*link & (LINK_TERMINATE | LINK_QH)) && (*link & LINK_ADDRESS) != physical)
        link = &((uhci_td *)cell_at(hc, *link))->link;

    if(!(*link & (LINK_TERMINATE | LINK_QH))) *link = t->link;
}

/** An isochronous endpoint: a TD for each packet it may queue, put in the frame list when the packet is. */
static bool open_iso(uhci_controller *hc, usb_device *d, endpoint *ep, const usb_endpoint *e)
{
    uhci_iso *iso = kzalloc(sizeof(*iso));

    if(!iso) return false;

    for(uint32_t i = 0; i < USB_ISO_PACKETS_MAX; i++)
        if(!(iso->tds[i] = cell_alloc(hc)))
        {
            for(uint32_t j = 0; j < i; j++) cell_free(hc, iso->tds[j]);

            kfree(iso);
            return false;
        }

    iso->in        = e->address & 0x80;
    iso->clock     = (iso_clock){0, iso_interval(d->speed, e->interval) / 8};
    ep->iso        = iso;
    ep->type       = USB_ENDPOINT_ISOCHRONOUS;
    ep->max_packet = e->max_packet & 0x7FF;
    ep->device     = d;
    ep->address    = e->address;
    ep->used       = true;
    return true;
}

/** Takes an isochronous endpoint's TDs out of the frame list and frees them, once the controller has left them. */
static void close_iso(uhci_controller *hc, endpoint *ep)
{
    uhci_iso *iso   = ep->iso;
    uint64_t  flags = cpu_save_flags_and_disable();

    iso->running = false;

    for(uint32_t i = 0; i < MAX_STREAMS; i++)
        if(hc->streams[i] == ep) hc->streams[i] = NULL;

    for(; iso->queued; iso->queued--, iso->head = (uint16_t)((iso->head + 1) % iso->packets))
        iso_unlink(hc, iso->tds[iso->head], iso->frames[iso->head]);

    cpu_restore_flags(flags);
    wait_frames(hc, 2);

    for(uint32_t i = 0; i < USB_ISO_PACKETS_MAX; i++) cell_free(hc, iso->tds[i]);

    if(iso->buffer) pmm_free(iso->buffer_physical, iso->buffer_pages);

    kfree(iso);
    base_memset(ep, 0, sizeof(*ep));
}

/** Queues packet @p index of a stream, @p length bytes, in the frame after the others', or a few frames on. */
static void iso_queue(uhci_controller *hc, endpoint *ep, uint16_t index, uint32_t length)
{
    uhci_iso *iso   = ep->iso;
    uhci_td  *t     = iso->tds[index];
    uint64_t  frame = iso_schedule(&iso->clock, iso_now(hc, iso) + ISO_LEAD);

    if(length > iso->packet_size) length = iso->packet_size;

    iso->frames[index] = frame;
    t->buffer          = (uint32_t)(iso->buffer_physical + (uint64_t)index * iso->packet_size);
    t->token           = iso_uhci_token(ep->device->address, ep->address, iso->in, length);
    t->status          = iso_uhci_status();
    t->link            = hc->frames[frame % FRAMES];
    __sync_synchronize();
    hc->frames[frame % FRAMES] = physical_of(hc, t);
    iso->queued++;
}

/** Hands packet @p index to the stream's callback with @p status and @p length; it is queued again. */
static void iso_hand(uhci_controller *hc, endpoint *ep, uint16_t index, int status, uint32_t length)
{
    uhci_iso      *iso    = ep->iso;
    usb_iso_packet packet = {iso->buffer + (size_t)index * iso->packet_size, length, status};

    if(!iso->running) return;

    iso->callback(iso->context, &packet);
    iso_queue(hc, ep, index, iso->in ? iso->packet_size : packet.length);
}

/**
 * On each tick: each packet whose frame has passed, in turn, taken out of the frame list, handed over and queued
 * again. One still active then was not reached, as its frame came before it was queued: it is lost.
 */
static void iso_poll(uhci_controller *hc, endpoint *ep)
{
    uhci_iso *iso = ep->iso;
    uint64_t  now = iso_now(hc, iso);

    while(iso->queued && iso->frames[iso->head] < now)
    {
        uint16_t index  = iso->head;
        uhci_td *t      = iso->tds[index];
        uint32_t status = t->status, length = 0;
        bool     ok = !(status & TD_ACTIVE) && iso_uhci_result(status, &length);

        t->status = 0;
        iso_unlink(hc, t, iso->frames[index]);
        iso->head = (uint16_t)((iso->head + 1) % iso->packets);
        iso->queued--;
        iso_hand(hc, ep, index, ok ? USB_ISO_OK : USB_ISO_ERROR, ok ? length : 0);
    }
}

static bool iso_start(usb_device *d, const usb_iso_stream *stream)
{
    uhci_controller *hc = of(d);
    device_state    *s  = d->gone ? NULL : d->host_data;
    endpoint        *ep = s ? &s->endpoints[endpoint_index(stream->endpoint)] : NULL;

    // The packets queued must stay within the frame list's 1024 frames.
    if(!ep || !ep->used || !ep->iso || stream->packet_size > ep->max_packet ||
       (uint32_t)stream->packets * ep->iso->clock.interval > FRAMES - 4 * ISO_LEAD)
        return false;

    uint64_t  flags = cpu_save_flags_and_disable();
    uhci_iso *iso   = ep->iso;
    bool      fits  = iso->buffer && iso->packets == stream->packets && iso->packet_size == stream->packet_size;
    bool      ok    = fits || !iso->queued;

    if(ok && !fits)
    {
        if(iso->buffer) pmm_free(iso->buffer_physical, iso->buffer_pages);

        iso->buffer_pages = (uint32_t)(((uint64_t)stream->packets * stream->packet_size + PAGE_SIZE - 1) / PAGE_SIZE);
        iso->buffer       = dma_alloc(iso->buffer_pages, &iso->buffer_physical);
        iso->packets      = iso->buffer ? stream->packets : 0;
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
        iso->callback = stream->callback;
        iso->context  = stream->context;
        iso->running  = true;

        for(uint16_t n = iso->queued; n < iso->packets; n++)
            iso_hand(hc, ep, (uint16_t)((iso->head + iso->queued) % iso->packets), USB_ISO_FRESH, 0);
    }

    cpu_restore_flags(flags);
    return ok && listed;
}

static void iso_stop(usb_device *d, uint8_t address)
{
    device_state *s     = d->host_data;
    endpoint     *ep    = s ? &s->endpoints[endpoint_index(address)] : NULL;
    uint64_t      flags = cpu_save_flags_and_disable();

    if(ep && ep->used && ep->iso) ep->iso->running = false;

    cpu_restore_flags(flags);
}

static bool open_endpoint(uhci_controller *hc, endpoint *ep, const usb_endpoint *e)
{
    ep->type        = e->type;
    ep->max_packet  = e->max_packet & 0x7FF;
    ep->toggle      = 0;
    ep->buffer_size = e->type == USB_ENDPOINT_INTERRUPT ? PAGE_SIZE
                      : e->type == USB_ENDPOINT_CONTROL ? CONTROL_BYTES
                                                        : BULK_BYTES;
    ep->buffer      = dma_alloc(ep->buffer_size / PAGE_SIZE, &ep->buffer_physical);
    ep->qh          = cell_alloc(hc);

    if(!ep->max_packet) ep->max_packet = 8;

    if(!ep->buffer || !ep->qh)
    {
        if(ep->buffer) pmm_free(ep->buffer_physical, ep->buffer_size / PAGE_SIZE);
        if(ep->qh) cell_free(hc, ep->qh);

        base_memset(ep, 0, sizeof(*ep));
        return false;
    }

    if(e->type == USB_ENDPOINT_CONTROL)
        ep->skeleton = SKEL_CONTROL;
    else if(e->type == USB_ENDPOINT_BULK)
        ep->skeleton = SKEL_BULK;
    else
    {
        // The longest interval, a power of two, that is not longer than the endpoint's.
        uint32_t level = 0;

        while(level < TREE_LEVELS - 1 && (2U << level) <= e->interval) level++;

        ep->skeleton = (uint8_t)level;
    }

    ep->qh->element = LINK_TERMINATE;
    ep->used        = true;
    link_qh(hc, ep);
    return true;
}

// ----- Devices

static int control(usb_device *d, const usb_setup *setup, void *data, uint32_t timeout);

static uint8_t address_alloc(uhci_controller *hc)
{
    for(uint8_t a = 1; a < 128; a++)
        if(!(hc->addresses[a / 32] >> (a % 32) & 1))
        {
            hc->addresses[a / 32] |= 1U << (a % 32);
            return a;
        }

    return 0;
}

static void address_free(uhci_controller *hc, uint8_t a) { hc->addresses[a / 32] &= ~(1U << (a % 32)); }

static void remove_device(usb_device *d)
{
    uhci_controller *hc = of(d);
    device_state    *s  = d->host_data;

    if(!s) return;

    for(int i = 0; i < 32; i++) close_endpoint(hc, &s->endpoints[i]);

    if(d->address) address_free(hc, d->address);

    kfree(s);
    d->host_data = NULL;
}

static bool add_device(usb_device *d)
{
    uhci_controller *hc = of(d);
    device_state    *s  = kzalloc(sizeof(*s));

    if(!s) return false;

    d->host_data = s;
    d->address   = 0;

    // Endpoint 0 at the default address, 8 bytes a packet until the device descriptor says.
    usb_endpoint ep0 = {0, USB_ENDPOINT_CONTROL, 8, 0, 0};
    uint8_t      a   = address_alloc(hc);

    if(!a || !open_endpoint(hc, &s->endpoints[0], &ep0))
    {
        if(a) address_free(hc, a);

        kfree(s);
        d->host_data = NULL;
        return false;
    }

    usb_setup setup = {0, USB_REQUEST_SET_ADDRESS, a, 0, 0};

    if(control(d, &setup, NULL, USB_CONTROL_TIMEOUT) < 0)
    {
        klog("uhci", "%s: set address failed", d->name);
        address_free(hc, a);
        remove_device(d);
        return false;
    }

    delay(2);  // The device takes its address; the descriptors carry it from now on.

    d->address = a;
    return true;
}

static bool set_max_packet0(usb_device *d, uint16_t max_packet)
{
    device_state *s = d->host_data;

    s->endpoints[0].max_packet = max_packet & 0x7FF ? max_packet & 0x7FF : 8;
    return true;
}

/** Hubs need nothing of the controller: low speed packets through them get their preamble from the LS bit. */
static bool set_hub(usb_device *d)
{
    (void)d;
    return true;
}

static bool configure_endpoint(usb_device *d, const usb_endpoint *e)
{
    uhci_controller *hc    = of(d);
    device_state    *s     = d->host_data;
    uint32_t         index = endpoint_index(e->address);

    if(!s || e->type == USB_ENDPOINT_CONTROL || index < 2) return false;

    close_endpoint(hc, &s->endpoints[index]);

    if(e->type == USB_ENDPOINT_ISOCHRONOUS ? open_iso(hc, d, &s->endpoints[index], e)
                                           : open_endpoint(hc, &s->endpoints[index], e))
        return true;

    klog("uhci", "%s: no memory for endpoint %02x", d->name, e->address);
    return false;
}

// ----- Transfers

static int control(usb_device *d, const usb_setup *setup, void *data, uint32_t timeout)
{
    uhci_controller *hc     = of(d);
    device_state    *s      = d->host_data;
    uint16_t         length = setup->length;

    if(d->gone || !s || length > CONTROL_BYTES - 64) return -1;

    endpoint *ep      = &s->endpoints[0];
    bool      in      = setup->request_type & USB_TYPE_IN;
    uint32_t  packet  = ep->max_packet;
    uint32_t  packets = (length + packet - 1) / packet;

    // The setup packet at the start of the buffer, the data after it.
    uint32_t base = (uint32_t)ep->buffer_physical;

    base_memcpy(ep->buffer, setup, sizeof(*setup));

    if(!in && length) base_memcpy(ep->buffer + 64, data, length);

    if(!build_chain(hc, ep, packets + 2)) return -1;

    uhci_td *t = ep->first;

    t->status = td_status(d, false);
    t->token  = td_token(d, 0, PID_SETUP, 0, 8);
    t->buffer = base;

    for(uint32_t i = 0; i < packets; i++)
    {
        uint32_t part = length - i * packet < packet ? length - i * packet : packet;

        t         = cell_at(hc, t->link);
        t->status = td_status(d, in);
        t->token  = td_token(d, 0, in ? PID_IN : PID_OUT, (i + 1) & 1, part);
        t->buffer = base + 64 + i * packet;
    }

    uhci_td *status_td = cell_at(hc, t->link);

    status_td->status = td_status(d, false);
    status_td->token  = td_token(d, 0, length && in ? PID_OUT : PID_IN, 1, 0);
    start_chain(hc, ep);

    uint64_t until  = timer_ticks() + timeout;
    int      result = wait_chain(ep, hc, until);

    // A short data packet stops the queue: the status stage follows it.
    if(result == RESULT_STOPPED && in)
    {
        uhci_td *stopped = cell_at(hc, ep->qh->element);

        if(stopped != status_td && !(stopped->status & TD_FAILED))
        {
            ep->qh->element = physical_of(hc, status_td);
            result          = wait_chain(ep, hc, until);
        }
    }

    uint32_t moved, completed;
    uint32_t error = read_chain(hc, ep, 1, packets, &moved, &completed);
    bool     ok    = result == RESULT_DONE && !error && !(status_td->status & TD_ACTIVE);

    take_back(hc, ep);

    if(result == RESULT_TIMEOUT) return -2;
    if(!ok || d->gone) return -1;
    if(!length) return 0;
    if(in && moved) base_memcpy(data, ep->buffer + 64, moved);

    return (int)moved;
}

/**
 * One chain of packets of a bulk or interrupt transfer, from or to the endpoint's buffer. The bytes moved, -1 on an
 * error or a stall, -2 on a timeout.
 */
static int transfer_part(uhci_controller *hc, usb_device *d, endpoint *ep, uint8_t address, uint32_t length,
                         uint32_t timeout)
{
    bool     in      = address & 0x80;
    uint32_t packet  = ep->max_packet;
    uint32_t packets = length ? (length + packet - 1) / packet : 1;

    if(!build_chain(hc, ep, packets)) return -1;

    uhci_td *t = ep->first;

    for(uint32_t i = 0; i < packets; i++, t = i < packets ? cell_at(hc, t->link) : t)
    {
        uint32_t part = length - i * packet < packet ? length - i * packet : packet;

        t->status = td_status(d, in);
        t->token  = td_token(d, address, in ? PID_IN : PID_OUT, (ep->toggle + i) & 1, part);
        t->buffer = (uint32_t)ep->buffer_physical + i * packet;
    }

    start_chain(hc, ep);

    int      result = wait_chain(ep, hc, timer_ticks() + timeout);
    uint32_t moved, completed;
    uint32_t error = read_chain(hc, ep, 0, packets - 1, &moved, &completed);

    // Every packet that went through flipped the toggle, a short one too.
    ep->toggle = (uint8_t)((ep->toggle + completed) & 1);
    take_back(hc, ep);

    if(result == RESULT_TIMEOUT) return -2;
    if(error) return -1;

    return (int)moved;
}

static int transfer(usb_device *d, uint8_t address, void *data, uint32_t length, uint32_t timeout)
{
    uhci_controller *hc = of(d);
    device_state    *s  = d->host_data;

    if(d->gone || !s || !s->endpoints[endpoint_index(address)].used) return -1;

    endpoint *ep    = &s->endpoints[endpoint_index(address)];
    bool      in    = address & 0x80;
    uint32_t  moved = 0;

    if(ep->callback || ep->iso) return -1;  // Its reports go to the listener, or its packets to the stream.

    do
    {
        uint32_t part = length - moved < ep->buffer_size ? length - moved : ep->buffer_size;

        if(!in) base_memcpy(ep->buffer, (uint8_t *)data + moved, part);

        int got = transfer_part(hc, d, ep, address, part, timeout);

        if(got < 0) return got;
        if(d->gone) return -1;
        if(in) base_memcpy((uint8_t *)data + moved, ep->buffer, (uint32_t)got);

        moved += (uint32_t)got;

        if((uint32_t)got < part) break;
    } while(moved < length);

    return (int)moved;
}

static bool clear_halt(usb_device *d, uint8_t address)
{
    device_state *s     = d->host_data;
    uint32_t      index = endpoint_index(address);

    if(!s || !s->endpoints[index].used || index < 2) return s && index < 2;
    if(s->endpoints[index].iso) return true;  // Isochronous endpoints have no halt and no toggle.

    // The data toggle starts again at DATA0, here and in the device; the queue is already empty.
    s->endpoints[index].toggle = 0;

    usb_setup setup = {USB_TYPE_ENDPOINT, USB_REQUEST_CLEAR_FEATURE, 0, address, 0};

    control(d, &setup, NULL, USB_CONTROL_TIMEOUT);
    return true;
}

/**
 * Makes the listened endpoint's descriptors active again, for its next report: a packet each, the last one shorter
 * when the length is not a multiple of the packet size; a short packet ends the report.
 */
static void arm_report(uhci_controller *hc, endpoint *ep)
{
    usb_device *d      = ep->device;
    uint32_t    packet = ep->max_packet;
    uhci_td    *t      = ep->first;

    // The queue head may still stop at one of them, after a short packet: it leaves them before they change.
    ep->qh->element = LINK_TERMINATE;
    __sync_synchronize();

    for(uint32_t i = 0; i < ep->count; i++, t = i < ep->count ? cell_at(hc, t->link) : t)
    {
        uint32_t part = ep->length - i * packet < packet ? ep->length - i * packet : packet;

        t->buffer = (uint32_t)ep->buffer_physical + i * packet;
        t->token  = td_token(d, ep->address, PID_IN, (ep->toggle + i) & 1, part);
        __sync_synchronize();
        t->status = td_status(d, true);
    }

    __sync_synchronize();
    ep->qh->element = physical_of(hc, ep->first);
}

static bool listen(usb_device *d, uint8_t address, uint16_t length, usb_report_callback callback, void *context_)
{
    uhci_controller *hc = of(d);
    device_state    *s  = d->host_data;

    if(!s || !(address & 0x80) || !s->endpoints[endpoint_index(address)].used || !length || length > PAGE_SIZE)
        return false;

    endpoint *ep = &s->endpoints[endpoint_index(address)];

    if(ep->callback || ep->iso) return false;

    // The chain of a listen that ended after its errors is taken back; then a descriptor for each packet of the report.
    if(ep->first) take_back(hc, ep);

    if(length > ep->buffer_size || !build_chain(hc, ep, (length + ep->max_packet - 1u) / ep->max_packet)) return false;

    uint64_t flags = cpu_save_flags_and_disable();
    bool     ok    = false;

    for(uint32_t i = 0; i < MAX_LISTENERS && !ok; i++)
        if(!hc->listeners[i])
        {
            ep->length       = length;
            ep->context      = context_;
            ep->callback     = callback;
            ep->errors       = 0;
            ep->device       = d;
            ep->address      = address;
            hc->listeners[i] = ep;
            ok               = true;
            arm_report(hc, ep);
        }

    cpu_restore_flags(flags);

    if(!ok) free_chain(hc, ep);

    return ok;
}

/**
 * Stops listening to an endpoint: its descriptors are taken back, and it is free for transfers again. Its queue head
 * leaves the schedule while they are counted, so that the packets of the report under way that went through move the
 * data toggle, and the next transfer or listen starts with the one the device expects.
 */
static void unlisten(usb_device *d, uint8_t address)
{
    uhci_controller *hc = of(d);
    device_state    *s  = d->host_data;

    if(!s || !s->endpoints[endpoint_index(address)].used || !s->endpoints[endpoint_index(address)].callback) return;

    endpoint *ep = &s->endpoints[endpoint_index(address)];

    stop_listening(hc, ep);
    unlink_qh(hc, ep);

    uint32_t moved, completed;

    read_chain(hc, ep, 0, ep->count - 1, &moved, &completed);
    ep->toggle      = (uint8_t)((ep->toggle + completed) & 1);
    ep->qh->element = LINK_TERMINATE;
    free_chain(hc, ep);
    link_qh(hc, ep);
}

// ----- Polling

static void queue_port_work(uhci_controller *hc);

/** A listened endpoint's report has come, or a descriptor failed: give it to the class driver, and ask again. */
static void poll_listener(uhci_controller *hc, endpoint *ep, uint32_t slot)
{
    uint32_t element = ep->qh->element;

    // Done when the element pointer ends the chain, or stops at a descriptor that failed or moved a short packet; an
    // inactive one that moved a whole packet is one the element pointer is about to leave.
    if(!(element & LINK_TERMINATE))
    {
        const uhci_td *t      = cell_at(hc, element);
        uint32_t       status = t->status;

        if(status & TD_ACTIVE || !(status & TD_FAILED || td_moved(t) < td_length(t))) return;
    }

    uint32_t moved, completed;
    uint32_t error = read_chain(hc, ep, 0, ep->count - 1, &moved, &completed);

    // Every packet that went through flipped the toggle, a short one too.
    ep->toggle = (uint8_t)((ep->toggle + completed) & 1);

    if(!error)
    {
        ep->errors = 0;
        ep->callback(ep->context, ep->buffer, moved);
    }
    else if(++ep->errors >= 3)
    {
        // A device that keeps failing has gone, or will be reset: its port change says which.
        hc->listeners[slot] = NULL;
        ep->callback        = NULL;
        return;
    }

    if(ep->callback) arm_report(hc, ep);
}

static void poll(uint64_t ticks)
{
    (void)ticks;

    for(uint32_t i = 0; i < controller_count; i++)
    {
        uhci_controller *hc = &controllers[i];

        if(!hc->running) continue;

        uint16_t status = read16(hc, REG_STATUS);

        if(status & (STS_SYSTEM | STS_PROCESS) && !hc->failed)
        {
            klog("uhci", "%s: %s error, status %04x", hc->host.name, status & STS_SYSTEM ? "host system" : "schedule",
                 status);
            hc->failed = true;
        }

        if(status & STS_ALL) write16(hc, REG_STATUS, status & STS_ALL);

        // Root ports have no interrupt of their own: their change bits are read.
        bool changed = false;

        for(uint32_t port = 1; port <= hc->ports; port++)
            if(port_read(hc, port) & PORT_CHANGES)
            {
                hc->port_changes |= 1U << port;
                changed = true;
            }

        if(changed) queue_port_work(hc);

        for(uint32_t l = 0; l < MAX_LISTENERS; l++)
        {
            endpoint *ep = hc->listeners[l];

            if(ep && ep->callback) poll_listener(hc, ep, l);
        }

        for(uint32_t i = 0; i < MAX_STREAMS; i++)
        {
            endpoint *ep = hc->streams[i];

            if(ep && ep->iso) iso_poll(hc, ep);
        }
    }
}

// ----- Ports

/** Resets a port and enables it, and says whether a device is there; its speed goes to @p speed. */
static bool reset_port(uhci_controller *hc, uint32_t port, uint8_t *speed)
{
    if(!(port_read(hc, port) & PORT_CCS)) return false;

    // The driver times the reset, and enables the port after it. No deferred work runs from here to SET_ADDRESS:
    // nothing else may answer at the default address.
    port_change(hc, port, PORT_PR, 0);
    delay(50);
    port_change(hc, port, 0, PORT_PR);

    for(uint32_t i = 0; i < 100 && port_read(hc, port) & PORT_PR; i++) cpu_pause();

    for(uint32_t tries = 0; tries < 10; tries++)
    {
        uint16_t status = port_read(hc, port);

        if(!(status & PORT_CCS)) return false;
        if(status & PORT_PE) break;

        port_change(hc, port, PORT_PE, PORT_CHANGES);
        delay(1);
    }

    port_change(hc, port, 0, PORT_CHANGES);
    delay(USB_RESET_RECOVERY);

    uint16_t status = port_read(hc, port);

    *speed = status & PORT_LSDA ? USB_SPEED_LOW : USB_SPEED_FULL;
    return (status & (PORT_CCS | PORT_PE)) == (PORT_CCS | PORT_PE);
}

static void root_port_changed(uhci_controller *hc, uint32_t port)
{
    uint16_t status = port_read(hc, port);

    port_change(hc, port, 0, status & PORT_CHANGES);

    // Gone, replaced, or disabled by the controller: the device that was there is forgotten.
    if(hc->roots[port] && (!(status & PORT_CCS) || status & PORT_CSC || !(status & PORT_PE)))
    {
        klog("usb", "%s disconnected", hc->roots[port]->name);
        usb_remove(hc->roots[port]);
        hc->roots[port] = NULL;
    }

    // A device that does not work is tried only now and then (usb_port_retry).
    if(!(status & PORT_CCS) || hc->roots[port] || !usb_port_may_try(&hc->retries[port])) return;

    uint8_t speed;

    timer_sleep(100);  // The connection settles.

    if(reset_port(hc, port, &speed)) hc->roots[port] = usb_enumerate(&hc->host, NULL, (uint8_t)port, speed);

    char name[24];

    base_snprintf(name, sizeof(name), "%s:%u", hc->host.name, port);
    usb_port_tried(&hc->retries[port], hc->roots[port] != NULL, name);
}

static void port_work(void *argument)
{
    uhci_controller *hc = argument;

    hc->port_work_queued = false;

    // Called inside itself (a wait runs work): the outer call sees the new changes.
    if(hc->in_port_work) return;

    hc->in_port_work = true;

    for(bool again = true; again;)
    {
        again = false;

        for(uint32_t port = 1; port <= hc->ports; port++)
        {
            uint64_t flags   = cpu_save_flags_and_disable();
            bool     changed = hc->port_changes >> port & 1;

            hc->port_changes &= ~(1U << port);
            cpu_restore_flags(flags);

            if(changed)
            {
                root_port_changed(hc, port);
                again = true;
            }
        }
    }

    hc->in_port_work = false;
}

static void queue_port_work(uhci_controller *hc)
{
    if(hc->port_work_queued || !hc->ready) return;

    hc->port_work_queued = work_defer(port_work, hc);
}

// ----- Controllers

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

static bool allocate_memory(uhci_controller *hc)
{
    hc->frames = dma_alloc(1, &hc->frames_physical);
    hc->pool   = dma_alloc(POOL_PAGES, &hc->pool_physical);

    if(!hc->frames || !hc->pool) return false;

    // Skeletons: each interrupt interval's leads to the next shorter one, the 1-frame one to control, then bulk.
    for(uint32_t i = 0; i < SKELETONS; i++)
    {
        hc->skeletons[i]          = cell_alloc(hc);
        hc->skeletons[i]->element = LINK_TERMINATE;
    }

    for(uint32_t i = 1; i < TREE_LEVELS; i++) hc->skeletons[i]->head = physical_of(hc, hc->skeletons[i - 1]) | LINK_QH;

    hc->skeletons[0]->head            = physical_of(hc, hc->skeletons[SKEL_CONTROL]) | LINK_QH;
    hc->skeletons[SKEL_CONTROL]->head = physical_of(hc, hc->skeletons[SKEL_BULK]) | LINK_QH;
    hc->skeletons[SKEL_BULK]->head    = LINK_TERMINATE;

    // Frame n enters at the longest interval that divides n, so the 2^k frame queues are visited every 2^k frames.
    for(uint32_t frame = 0; frame < 1024; frame++)
    {
        uint32_t level = frame ? (uint32_t)__builtin_ctz(frame) : TREE_LEVELS - 1;

        if(level > TREE_LEVELS - 1) level = TREE_LEVELS - 1;

        hc->frames[frame] = physical_of(hc, hc->skeletons[level]) | LINK_QH;
    }

    return true;
}

/**
 * Tells whether the controller that was just set running counts frames. A real one moves its frame number every
 * millisecond, but VMware's moves it only now and then, many frames at a time, and may still read frame 0 several
 * milliseconds after it runs: so it is given up to START_MS for its first frame.
 */
static bool counts_frames(uhci_controller *hc)
{
    uint64_t until = timer_ticks() + START_MS;

    while(!(read16(hc, REG_STATUS) & STS_HALTED) && !(read16(hc, REG_FRAME) & 0x7FF))
    {
        if(timer_ticks() >= until) return false;

        cpu_pause();
    }

    return !(read16(hc, REG_STATUS) & STS_HALTED);
}

/** Takes the controller from the firmware's legacy support, resets it and starts it on the schedule. */
static bool start_controller(uhci_controller *hc)
{
    if(!allocate_memory(hc)) return false;

    // No more SMIs nor keyboard emulation, and no legacy interrupt either: the driver polls.
    pci_write16(hc->pci, LEGSUP, LEGSUP_RWC_ONLY);
    write16(hc, REG_INTERRUPTS, 0);
    write16(hc, REG_COMMAND, 0);
    delay(2);  // It halts at the end of its frame.

    // A global reset resets the bus too; then the controller's own.
    write16(hc, REG_COMMAND, CMD_GRESET);
    delay(50);
    write16(hc, REG_COMMAND, 0);
    delay(10);
    write16(hc, REG_COMMAND, CMD_HCRESET);

    uint64_t until = timer_ticks() + 20;

    while(read16(hc, REG_COMMAND) & CMD_HCRESET)
    {
        if(timer_ticks() >= until) return false;

        cpu_pause();
    }

    write16(hc, REG_INTERRUPTS, 0);
    write16(hc, REG_STATUS, STS_ALL);
    outl((uint16_t)(hc->io + REG_FRAME_BASE), (uint32_t)hc->frames_physical);
    write16(hc, REG_FRAME, 0);
    outb((uint16_t)(hc->io + REG_SOF), 64);  // The default frame length: 12000 bit times.
    write16(hc, REG_COMMAND, CMD_RUN | CMD_CONFIGURED | CMD_MAX64);
    return counts_frames(hc);
}

/** Counts the root ports: those that exist read bit 7 as 1. */
static uint32_t count_ports(uhci_controller *hc, uint64_t io_size)
{
    uint32_t ports = 0;

    while(ports < MAX_PORTS && REG_PORT + 2 * ports + 2 <= io_size)
    {
        uint16_t status = read16(hc, REG_PORT + 2 * ports);

        if(!(status & PORT_PRESENT) || status == 0xFFFF) break;

        ports++;
    }

    return ports < 2 ? 2 : ports;
}

static void init_controller(const pci_device *pci)
{
    if(controller_count == MAX_CONTROLLERS) return;

    uhci_controller *hc = &controllers[controller_count];
    pci_bar          bar;

    if(!pci_read_bar(pci, 4, &bar) || !bar.io || !bar.address || bar.address > 0xFFFF) return;

    hc->pci       = pci;
    hc->io        = (uint16_t)bar.address;
    hc->host.ops  = &ops;
    hc->host.data = hc;
    base_snprintf(hc->host.name, sizeof(hc->host.name), "uhci%u", controller_count);
    pci_enable(pci);
    controller_count++;

    if(!start_controller(hc))
    {
        klog("uhci", "controller %02x:%02x.%u does not start", pci->bus, pci->device, pci->function);
        return;
    }

    hc->ports   = count_ports(hc, bar.size);
    hc->running = true;

    klog("uhci", "controller %02x:%02x.%u, I/O %04x, %u ports, polled", pci->bus, pci->device, pci->function, hc->io,
         hc->ports);

    // The ports are powered; their connections settle.
    timer_sleep(100);

    for(uint32_t port = 1; port <= hc->ports; port++)
    {
        uint8_t speed;

        port_change(hc, port, 0, PORT_CHANGES);

        if(port_read(hc, port) & PORT_CCS && reset_port(hc, port, &speed))
            hc->roots[port] = usb_enumerate(&hc->host, NULL, (uint8_t)port, speed);
    }

    // The changes the scan made, and any since.
    hc->ready = true;
    queue_port_work(hc);
}

void uhci_init(void)
{
    const pci_device *pci;

    for(uint32_t i = 0; (pci = pci_find_class(0x0C, 0x03, 0x00, i)); i++)
    {
        // The tick looks at the controllers from their first transfer on.
        if(!i) timer_on_tick(poll);

        init_controller(pci);
    }
}