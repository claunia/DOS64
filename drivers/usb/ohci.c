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
 * @file ohci.c
 * @brief The OHCI (USB 1.1) host controller driver.
 *
 * Endpoint descriptors on the control and bulk lists and in a tree of interrupt lists, transfer descriptors queued
 * behind each endpoint's dummy, the firmware's handoff, and the root hub's ports with hot-plugging. Everything is
 * polled on the timer tick: transfers wait until their endpoint's queue is empty or halted, reading each descriptor's
 * condition code, so the done queue is only emptied; interrupt IN endpoints, once listened to, are looked at on each
 * tick and queued again as each report arrives.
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
#include "ohci.h"

#define MAX_CONTROLLERS 8
#define MAX_PORTS       15
#define MAX_LISTENERS   32
#define MAX_STREAMS     8                          ///< Isochronous streams a controller runs at once.
#define ISO_TDS         (USB_ISO_PACKETS_MAX + 1)  ///< An isochronous endpoint's TDs: a packet each, and the dummy.
#define ISO_TD_BYTES    32
#define ISO_LEAD        2  ///< Frames ahead of the current one that a stream that starts or fell behind is queued at.
#define POOL_PAGES      4  ///< Endpoint and transfer descriptors, 16 bytes each.
#define POOL_CELLS      (POOL_PAGES * PAGE_SIZE / 16)
#define BULK_BYTES      0x2000  ///< What one transfer descriptor moves: two pages, crossing one boundary.
#define OUT_PACKETS     32u     ///< The packets of a transfer descriptor that goes out.
#define LOW_4G          0x100000000ULL

// Registers.
#define HC_REVISION     0x00
#define HC_CONTROL      0x04
#define HC_COMMAND      0x08
#define HC_INT_STATUS   0x0C
#define HC_INT_DISABLE  0x14
#define HC_HCCA         0x18
#define HC_CONTROL_HEAD 0x20
#define HC_CONTROL_CUR  0x24
#define HC_BULK_HEAD    0x28
#define HC_BULK_CUR     0x2C
#define HC_FM_INTERVAL  0x34
#define HC_FM_NUMBER    0x3C
#define HC_PERIODIC     0x40
#define HC_LS_THRESHOLD 0x44
#define HC_RH_DESC_A    0x48
#define HC_RH_STATUS    0x50
#define HC_RH_PORT      0x54   ///< And 4 more for each port after the first.
#define HCE_CONTROL     0x100  ///< Legacy keyboard emulation, when the revision register says it is there.

#define CTL_CBSR_4      3  ///< Four control EDs for each bulk one.
#define CTL_PLE         (1U << 2)
#define CTL_IE          (1U << 3)  ///< The isochronous EDs at the end of the periodic list are run.
#define CTL_CLE         (1U << 4)
#define CTL_BLE         (1U << 5)
#define CTL_HCFS        (3U << 6)
#define CTL_RESET       (0U << 6)
#define CTL_RESUME      (1U << 6)
#define CTL_OPERATIONAL (2U << 6)
#define CTL_IR          (1U << 8)  ///< Interrupts go to SMM: the firmware owns the controller.

#define CMD_HCR (1U << 0)
#define CMD_CLF (1U << 1)
#define CMD_BLF (1U << 2)
#define CMD_OCR (1U << 3)

#define INT_SO   (1U << 0)
#define INT_WDH  (1U << 1)
#define INT_SF   (1U << 2)
#define INT_RD   (1U << 3)
#define INT_UE   (1U << 4)
#define INT_FNO  (1U << 5)
#define INT_RHSC (1U << 6)
#define INT_ALL  0xC000007FU

#define RHA_PSM  (1U << 8)
#define RHA_NPS  (1U << 9)
#define RHS_LPSC (1U << 16)  ///< Written: power every port.

// Port status, as read; and as written, where each bit is a command.
#define PORT_CCS     (1U << 0)  ///< Written: clear the enable.
#define PORT_PES     (1U << 1)  ///< Written: enable.
#define PORT_PRS     (1U << 4)  ///< Written: reset.
#define PORT_PPS     (1U << 8)  ///< Written: power.
#define PORT_LSDA    (1U << 9)
#define PORT_CSC     (1U << 16)
#define PORT_PESC    (1U << 17)
#define PORT_PRSC    (1U << 20)
#define PORT_CHANGES 0x001F0000U

// Endpoint descriptors.
#define ED_LOW_SPEED (1U << 13)
#define ED_SKIP      (1U << 14)
#define ED_HALTED    1U
#define ED_CARRY     2U

// Transfer descriptors.
#define TD_ROUNDING     (1U << 18)  ///< A short packet is no error.
#define TD_SETUP        (0U << 19)
#define TD_OUT          (1U << 19)
#define TD_IN           (2U << 19)
#define TD_NO_INTERRUPT (7U << 21)
#define TD_DATA0        (2U << 24)
#define TD_DATA1        (3U << 24)
#define TD_NOT_ACCESSED (15U << 28)

#define CC_NO_ERROR     0
#define CC_STALL        4
#define CC_NOT_ACCESSED 14

#define LIST_CONTROL  0
#define LIST_BULK     1
#define LIST_PERIODIC 2

#define TREE_LEVELS 6  ///< Interrupt lists polled every 1, 2, 4, 8, 16 and 32 frames.
#define TREE_NODES  63

typedef struct
{
    volatile uint32_t control, tail, head, next;
} ohci_ed;

typedef struct
{
    volatile uint32_t control, buffer, next, end;
} ohci_td;

typedef struct
{
    volatile uint32_t interrupt_table[32];
    volatile uint16_t frame_number;
    volatile uint16_t pad;
    volatile uint32_t done_head;
} ohci_hcca;

/** What one transfer descriptor of a transfer asks for. */
typedef struct
{
    uint32_t control;
    uint32_t buffer;
    uint32_t length;
} td_spec;

/**
 * An isochronous endpoint's stream (D347): a TD for each packet, from a ring of ISO_TDS whose NextTDs lead each to the
 * next; the ED's tail is the TD after the last queued, so the TDs queued are a run from the oldest, retired in turn.
 */
typedef struct
{
    usb_iso_callback   callback;
    void              *context;
    volatile bool      running;
    bool               in;
    uint16_t           packets;
    uint32_t           packet_size;
    uint8_t           *buffer;  ///< Each packet's, one after the other.
    uint64_t           buffer_physical;
    uint32_t           buffer_pages;
    volatile uint32_t *tds;  ///< ISO_TDS of ISO_TD_BYTES each.
    uint64_t           tds_physical;
    uint16_t           head, queued;  ///< The oldest packet queued, and how many are.
    uint16_t           td_head;       ///< The oldest packet's TD.
    uint32_t           lengths[USB_ISO_PACKETS_MAX];
    iso_clock          clock;
    uint64_t           frame;  ///< The controller's frame number, made 64 bits long.
} ohci_iso;

typedef struct
{
    bool     used;
    uint8_t  type;  ///< USB_ENDPOINT_*.
    uint8_t  list;  ///< LIST_*.
    uint8_t  node;  ///< Its node of the interrupt tree.
    ohci_ed *ed;
    ohci_td *tail;  ///< The dummy the controller stops at.

    // A transfer queued and not finished.
    ohci_td *queued[3];
    uint32_t starts[3], lengths[3];
    uint32_t queued_count;

    // Its bounce buffer.
    uint8_t *buffer;
    uint64_t buffer_physical;
    uint32_t buffer_size;

    // Listening: each report goes to the callback, and the transfer is queued again.
    usb_report_callback callback;
    void               *context;
    uint16_t            length;
    uint8_t             errors;

    ohci_iso *iso;  ///< An isochronous endpoint's stream.
} endpoint;

typedef struct
{
    endpoint endpoints[32];  ///< By endpoint number, twice, the odd ones IN: control is 0.
} device_state;

typedef struct
{
    usb_host          host;
    const pci_device *pci;
    volatile uint8_t *regs;
    uint32_t          ports;
    bool              running;

    ohci_hcca *hcca;
    uint64_t   hcca_physical;
    uint8_t   *pool;
    uint64_t   pool_physical;
    uint64_t   pool_used[POOL_CELLS / 64];
    ohci_ed   *tree[TREE_NODES];
    uint32_t   tree_load[TREE_NODES];
    uint32_t   addresses[4];  ///< USB addresses in use, a bit each; 0 is the default one.

    endpoint *volatile listeners[MAX_LISTENERS];
    endpoint *volatile streams[MAX_STREAMS];  ///< Isochronous endpoints with a stream started once.

    usb_device *roots[MAX_PORTS + 1];

    usb_port_retry    retries[MAX_PORTS + 1];
    volatile uint32_t port_changes;  ///< Ports with a change to look at, a bit each.
    volatile bool     port_work_queued;
    bool              ready;         ///< The first scan of the ports is done: changes are looked at as they come.
    bool              in_port_work;  ///< Waits run pending work: the port work must not run inside itself.
} ohci_controller;

static ohci_controller controllers[MAX_CONTROLLERS];
static uint32_t        controller_count;

static ohci_controller *of(const usb_device *d) { return d->host->data; }

// ----- Registers and waits

static uint32_t read32(ohci_controller *hc, uint32_t reg) { return *(volatile uint32_t *)(hc->regs + reg); }

static void write32(ohci_controller *hc, uint32_t reg, uint32_t value)
{ *(volatile uint32_t *)(hc->regs + reg) = value; }

static uint32_t port_read(ohci_controller *hc, uint32_t port) { return read32(hc, HC_RH_PORT + 4 * (port - 1)); }

static void port_write(ohci_controller *hc, uint32_t port, uint32_t value)
{ write32(hc, HC_RH_PORT + 4 * (port - 1), value); }

static bool wait_register(ohci_controller *hc, uint32_t reg, uint32_t mask, uint32_t value, uint32_t milliseconds)
{
    uint64_t until = timer_ticks() + milliseconds + 1;

    while((read32(hc, reg) & mask) != value)
    {
        if(timer_ticks() >= until) return false;

        cpu_pause();
    }

    return true;
}

/** Waits without running deferred work, so that nothing else talks to the bus meanwhile. */
static void delay(uint32_t milliseconds)
{
    uint64_t until = timer_ticks() + milliseconds + 1;

    while(timer_ticks() < until) cpu_pause();
}

/** Waits until the controller has started @p frames new frames, so that it no longer looks at what was unlinked. */
static void wait_frames(ohci_controller *hc, uint16_t frames)
{
    uint16_t start = (uint16_t)read32(hc, HC_FM_NUMBER);
    uint64_t until = timer_ticks() + frames + 10;

    while((uint16_t)((uint16_t)read32(hc, HC_FM_NUMBER) - start) < frames && timer_ticks() < until) cpu_pause();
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

static uint32_t physical_of(ohci_controller *hc, const volatile void *cell)
{ return (uint32_t)(hc->pool_physical + (uint64_t)((const volatile uint8_t *)cell - hc->pool)); }

static void *cell_at(ohci_controller *hc, uint32_t physical) { return hc->pool + (physical - hc->pool_physical); }

/** A zeroed 16-byte cell of the pool, for an ED or a TD. */
static void *cell_alloc(ohci_controller *hc)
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

static void cell_free(ohci_controller *hc, volatile void *cell)
{
    uint32_t index = (uint32_t)((const volatile uint8_t *)cell - hc->pool) / 16;
    uint64_t flags = cpu_save_flags_and_disable();

    hc->pool_used[index / 64] &= ~(1ULL << (index % 64));
    cpu_restore_flags(flags);
}

// ----- Transfer descriptors

/**
 * Queues a transfer of @p count descriptors on an idle endpoint: the first fills its dummy, and a new dummy follows the
 * last. The controller starts on them once the ED's tail moves.
 */
static bool queue(ohci_controller *hc, endpoint *ep, const td_spec *specs, uint32_t count)
{
    ohci_td *tds[4] = {ep->tail};

    for(uint32_t i = 1; i <= count; i++)
        if(!(tds[i] = cell_alloc(hc)))
        {
            for(uint32_t j = 1; j < i; j++) cell_free(hc, tds[j]);

            return false;
        }

    for(uint32_t i = 0; i < count; i++)
    {
        ohci_td *t = tds[i];

        t->buffer      = specs[i].length ? specs[i].buffer : 0;
        t->end         = specs[i].length ? specs[i].buffer + specs[i].length - 1 : 0;
        t->next        = physical_of(hc, tds[i + 1]);
        t->control     = specs[i].control | TD_NOT_ACCESSED;
        ep->queued[i]  = t;
        ep->starts[i]  = specs[i].buffer;
        ep->lengths[i] = specs[i].length;
    }

    ep->queued_count = count;
    ep->tail         = tds[count];
    __sync_synchronize();
    ep->ed->tail = physical_of(hc, ep->tail);

    if(ep->list == LIST_CONTROL)
        write32(hc, HC_COMMAND, CMD_CLF);
    else if(ep->list == LIST_BULK)
        write32(hc, HC_COMMAND, CMD_BLF);

    return true;
}

/** The controller has retired every descriptor queued, or stopped at an error. */
static bool finished(const endpoint *ep)
{
    uint32_t head = ep->ed->head;

    return (head & ED_HALTED) || (head & ~0xFU) == ep->ed->tail;
}

/**
 * Takes back the descriptors of a finished transfer: the bytes the @p data th moved go to @p moved, and the first error
 * is returned (CC_NO_ERROR when there is none). A halted endpoint is restarted, its queue emptied.
 */
static uint32_t take_back(ohci_controller *hc, endpoint *ep, uint32_t data, uint32_t *moved)
{
    uint32_t error = CC_NO_ERROR;

    *moved = 0;

    for(uint32_t i = 0; i < ep->queued_count; i++)
    {
        ohci_td *t    = ep->queued[i];
        uint32_t code = t->control >> 28;

        if(code == CC_NO_ERROR && i == data)
            *moved = t->buffer ? t->buffer - ep->starts[i] : ep->lengths[i];
        else if(code != CC_NO_ERROR && error == CC_NO_ERROR)
            error = code;

        cell_free(hc, t);
    }

    // What the halt left in the queue is freed above; the toggle carries on.
    if(ep->ed->head & ED_HALTED) ep->ed->head = ep->ed->tail | (ep->ed->head & ED_CARRY);

    ep->queued_count = 0;
    return error;
}

/** Takes a transfer back from an endpoint the controller may be working on: it is skipped while its queue is emptied.
 */
static void cancel(ohci_controller *hc, endpoint *ep)
{
    uint32_t moved;

    ep->ed->control |= ED_SKIP;
    wait_frames(hc, 2);
    ep->ed->head = ep->ed->tail | (ep->ed->head & ED_CARRY);
    take_back(hc, ep, 0, &moved);
    ep->ed->control &= ~ED_SKIP;
}

/** Waits for a transfer queued on an endpoint; its error, or CC_NOT_ACCESSED when it timed out and was cancelled. */
static uint32_t wait_transfer(ohci_controller *hc, endpoint *ep, uint32_t data, uint32_t *moved, uint32_t timeout)
{
    uint64_t until = timer_ticks() + timeout;

    while(!finished(ep))
    {
        if(timer_ticks() >= until)
        {
            cancel(hc, ep);
            *moved = 0;
            return CC_NOT_ACCESSED;
        }

        cpu_pause();
    }

    return take_back(hc, ep, data, moved);
}

// ----- Endpoints

static uint32_t endpoint_index(uint8_t address) { return (address & 15) * 2 + (address & 0x80 ? 1 : 0); }

static uint32_t ed_control(const usb_device *d, uint8_t address, uint16_t max_packet)
{
    return (uint32_t)d->address | (uint32_t)(address & 15) << 7 | (d->speed == USB_SPEED_LOW ? ED_LOW_SPEED : 0) |
           (uint32_t)(max_packet & 0x7FF) << 16;
}

/** The interrupt tree's node at @p level (polled every 2^level frames), @p slot of 2^level. */
static uint32_t tree_index(uint32_t level, uint32_t slot) { return (1U << level) - 1 + slot; }

/** Puts an endpoint's ED on its list: the head of control and bulk, or the least used node of its interval. */
static void link_ed(ohci_controller *hc, endpoint *ep, uint8_t interval)
{
    uint32_t physical = physical_of(hc, ep->ed);

    if(ep->list == LIST_PERIODIC)
    {
        uint32_t level = 0;

        while(level < TREE_LEVELS - 1 && (2U << level) <= interval) level++;

        uint32_t best = tree_index(level, 0);

        for(uint32_t slot = 1; slot < 1U << level; slot++)
            if(hc->tree_load[tree_index(level, slot)] < hc->tree_load[best]) best = tree_index(level, slot);

        ohci_ed *node = hc->tree[best];

        ep->node     = (uint8_t)best;
        ep->ed->next = node->next;
        __sync_synchronize();
        node->next = physical;
        hc->tree_load[best]++;
        return;
    }

    uint32_t head = ep->list == LIST_CONTROL ? HC_CONTROL_HEAD : HC_BULK_HEAD;

    ep->ed->next = read32(hc, head);
    __sync_synchronize();
    write32(hc, head, physical);
}

/** Takes an endpoint's ED off its list, once the controller can no longer be looking at it. */
static void unlink_ed(ohci_controller *hc, endpoint *ep)
{
    uint32_t physical = physical_of(hc, ep->ed);

    ep->ed->control |= ED_SKIP;

    if(ep->list == LIST_PERIODIC)
    {
        ohci_ed *previous = hc->tree[ep->node];

        while(previous->next && previous->next != physical) previous = cell_at(hc, previous->next);

        if(previous->next == physical) previous->next = ep->ed->next;

        hc->tree_load[ep->node]--;
        wait_frames(hc, 2);
        return;
    }

    // Control and bulk lists: stopped while the ED goes, as the controller keeps its place in them across frames.
    uint32_t enable  = ep->list == LIST_CONTROL ? CTL_CLE : CTL_BLE;
    uint32_t head    = ep->list == LIST_CONTROL ? HC_CONTROL_HEAD : HC_BULK_HEAD;
    uint32_t current = ep->list == LIST_CONTROL ? HC_CONTROL_CUR : HC_BULK_CUR;

    write32(hc, HC_CONTROL, read32(hc, HC_CONTROL) & ~enable);
    wait_frames(hc, 1);

    if(read32(hc, head) == physical)
        write32(hc, head, ep->ed->next);
    else
    {
        uint32_t at = read32(hc, head);

        while(at)
        {
            ohci_ed *e = cell_at(hc, at);

            if(e->next == physical)
            {
                e->next = ep->ed->next;
                break;
            }

            at = e->next;
        }
    }

    if(read32(hc, current) == physical) write32(hc, current, 0);

    write32(hc, HC_CONTROL, read32(hc, HC_CONTROL) | enable);
}

static void stop_listening(ohci_controller *hc, endpoint *ep)
{
    uint64_t flags = cpu_save_flags_and_disable();

    for(uint32_t i = 0; i < MAX_LISTENERS; i++)
        if(hc->listeners[i] == ep) hc->listeners[i] = NULL;

    ep->callback = NULL;
    cpu_restore_flags(flags);
}

static void close_iso(ohci_controller *hc, endpoint *ep);

static void close_endpoint(ohci_controller *hc, endpoint *ep)
{
    if(!ep->used) return;

    stop_listening(hc, ep);

    if(ep->iso)
    {
        close_iso(hc, ep);
        return;
    }

    unlink_ed(hc, ep);

    uint32_t moved;

    take_back(hc, ep, 0, &moved);
    cell_free(hc, ep->tail);
    cell_free(hc, ep->ed);

    if(ep->buffer) pmm_free(ep->buffer_physical, (ep->buffer_size + PAGE_SIZE - 1) / PAGE_SIZE);

    base_memset(ep, 0, sizeof(*ep));
}

// ----- Isochronous streams (D347)

/** An isochronous endpoint's TD @p i, as the controller sees it. */
static volatile uint32_t *iso_td(const ohci_iso *iso, uint32_t i) { return iso->tds + i * (ISO_TD_BYTES / 4); }

/**
 * Opens an isochronous endpoint: its ED, of isochronous TDs and the direction it says, at the end of the frame's
 * periodic list, after every interrupt ED, as OHCI wants them; and its ring of TDs, the first the dummy.
 */
static bool open_iso(ohci_controller *hc, usb_device *d, endpoint *ep, const usb_endpoint *e)
{
    uint32_t pages = (ISO_TDS * ISO_TD_BYTES + PAGE_SIZE - 1) / PAGE_SIZE;

    ep->iso = kzalloc(sizeof(*ep->iso));
    ep->ed  = cell_alloc(hc);

    if(ep->iso) ep->iso->tds = dma_alloc(pages, &ep->iso->tds_physical);

    if(!ep->iso || !ep->iso->tds || !ep->ed)
    {
        if(ep->iso && ep->iso->tds) pmm_free(ep->iso->tds_physical, pages);
        if(ep->ed) cell_free(hc, ep->ed);

        kfree(ep->iso);
        base_memset(ep, 0, sizeof(*ep));
        return false;
    }

    bool in = e->address & 0x80;

    ep->type        = USB_ENDPOINT_ISOCHRONOUS;
    ep->list        = LIST_PERIODIC;
    ep->node        = 0;
    ep->iso->in     = in;
    ep->iso->clock  = (iso_clock){0, iso_interval(d->speed, e->interval) / 8};
    ep->ed->control = ed_control(d, e->address, e->max_packet) | ISO_OHCI_ED_FORMAT | (in ? 2U : 1U) << 11;
    ep->ed->tail    = (uint32_t)ep->iso->tds_physical;
    ep->ed->head    = (uint32_t)ep->iso->tds_physical;
    ep->ed->next    = 0;
    ep->used        = true;

    ohci_ed *last = hc->tree[0];

    while(last->next) last = cell_at(hc, last->next);

    __sync_synchronize();
    last->next = physical_of(hc, ep->ed);
    hc->tree_load[0]++;
    return true;
}

/** Closes an isochronous endpoint, once the controller no longer looks at its ED. */
static void close_iso(ohci_controller *hc, endpoint *ep)
{
    ohci_iso *iso   = ep->iso;
    uint64_t  flags = cpu_save_flags_and_disable();

    iso->running = false;

    for(uint32_t i = 0; i < MAX_STREAMS; i++)
        if(hc->streams[i] == ep) hc->streams[i] = NULL;

    cpu_restore_flags(flags);
    unlink_ed(hc, ep);
    pmm_free(iso->tds_physical, (ISO_TDS * ISO_TD_BYTES + PAGE_SIZE - 1) / PAGE_SIZE);

    if(iso->buffer) pmm_free(iso->buffer_physical, iso->buffer_pages);

    kfree(iso);
    cell_free(hc, ep->ed);
    base_memset(ep, 0, sizeof(*ep));
}

/** Queues packet @p index of a stream after the others, in the frame after theirs, or a few frames on. */
static void iso_queue(ohci_controller *hc, endpoint *ep, uint16_t index)
{
    ohci_iso *iso = ep->iso;
    uint32_t  td = (iso->td_head + iso->queued) % ISO_TDS, next = (td + 1) % ISO_TDS;
    uint32_t  fill[ISO_OHCI_TD_DWORDS];

    if(iso->lengths[index] > iso->packet_size) iso->lengths[index] = iso->packet_size;

    iso->frame = iso_frame_extend(iso->frame, read32(hc, HC_FM_NUMBER) & 0xFFFF, 16);

    uint64_t frame = iso_schedule(&iso->clock, iso->frame + ISO_LEAD);

    iso_ohci_fill(fill, (uint16_t)frame, (uint32_t)(iso->buffer_physical + (uint64_t)index * iso->packet_size),
                  iso->lengths[index], (uint32_t)iso->tds_physical + next * ISO_TD_BYTES);

    for(uint32_t i = 0; i < ISO_OHCI_TD_DWORDS; i++) iso_td(iso, td)[i] = fill[i];

    iso->queued++;
    __sync_synchronize();
    ep->ed->tail = (uint32_t)iso->tds_physical + next * ISO_TD_BYTES;
}

/** Hands packet @p index to the stream's callback with @p status and @p length; it is queued again. */
static void iso_hand(ohci_controller *hc, endpoint *ep, uint16_t index, int status, uint32_t length)
{
    ohci_iso      *iso    = ep->iso;
    usb_iso_packet packet = {iso->buffer + (size_t)index * iso->packet_size, length, status};

    if(!iso->running) return;

    iso->callback(iso->context, &packet);
    iso->lengths[index] = iso->in ? iso->packet_size : packet.length;
    iso_queue(hc, ep, index);
}

/** On each tick: each packet the controller retired, in turn, handed over and queued again. */
static void iso_poll(ohci_controller *hc, endpoint *ep)
{
    ohci_iso *iso = ep->iso;

    while(iso->queued)
    {
        uint32_t td[ISO_OHCI_TD_DWORDS];

        for(uint32_t i = 0; i < ISO_OHCI_TD_DWORDS; i++) td[i] = iso_td(iso, iso->td_head)[i];

        if(!iso_ohci_retired(td)) break;

        uint16_t index = iso->head;
        uint32_t length;
        bool     ok = iso_ohci_result(td, iso->in, iso->lengths[index], &length);

        iso->head    = (uint16_t)((iso->head + 1) % iso->packets);
        iso->td_head = (uint16_t)((iso->td_head + 1) % ISO_TDS);
        iso->queued--;
        iso_hand(hc, ep, index, ok ? USB_ISO_OK : USB_ISO_ERROR, ok ? length : 0);
    }
}

static bool iso_start(usb_device *d, const usb_iso_stream *stream)
{
    ohci_controller *hc = of(d);
    device_state    *s  = d->gone ? NULL : d->host_data;
    endpoint        *ep = s ? &s->endpoints[endpoint_index(stream->endpoint)] : NULL;

    if(!ep || !ep->used || !ep->iso || stream->packet_size > (ep->ed->control >> 16 & 0x7FF)) return false;

    uint64_t  flags = cpu_save_flags_and_disable();
    ohci_iso *iso   = ep->iso;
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

    // Looked at on each tick from the first start until the endpoint closes.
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

static bool open_endpoint(ohci_controller *hc, usb_device *d, endpoint *ep, const usb_endpoint *e)
{
    if(e->type == USB_ENDPOINT_ISOCHRONOUS) return open_iso(hc, d, ep, e);

    ep->type        = e->type;
    ep->list        = e->type == USB_ENDPOINT_CONTROL ? LIST_CONTROL
                      : e->type == USB_ENDPOINT_BULK  ? LIST_BULK
                                                      : LIST_PERIODIC;
    ep->buffer_size = e->type == USB_ENDPOINT_INTERRUPT ? PAGE_SIZE : BULK_BYTES;
    ep->buffer      = dma_alloc(ep->buffer_size / PAGE_SIZE, &ep->buffer_physical);
    ep->ed          = cell_alloc(hc);
    ep->tail        = cell_alloc(hc);

    if(!ep->buffer || !ep->ed || !ep->tail)
    {
        if(ep->buffer) pmm_free(ep->buffer_physical, ep->buffer_size / PAGE_SIZE);
        if(ep->ed) cell_free(hc, ep->ed);
        if(ep->tail) cell_free(hc, ep->tail);

        base_memset(ep, 0, sizeof(*ep));
        return false;
    }

    ep->ed->control = ed_control(d, e->address, e->max_packet);
    ep->ed->tail    = physical_of(hc, ep->tail);
    ep->ed->head    = physical_of(hc, ep->tail);
    ep->used        = true;
    link_ed(hc, ep, e->interval);
    return true;
}

// ----- Devices

static int control(usb_device *d, const usb_setup *setup, void *data, uint32_t timeout);

static uint8_t address_alloc(ohci_controller *hc)
{
    for(uint8_t a = 1; a < 128; a++)
        if(!(hc->addresses[a / 32] >> (a % 32) & 1))
        {
            hc->addresses[a / 32] |= 1U << (a % 32);
            return a;
        }

    return 0;
}

static void address_free(ohci_controller *hc, uint8_t a) { hc->addresses[a / 32] &= ~(1U << (a % 32)); }

static void remove_device(usb_device *d)
{
    ohci_controller *hc = of(d);
    device_state    *s  = d->host_data;

    if(!s) return;

    for(int i = 0; i < 32; i++) close_endpoint(hc, &s->endpoints[i]);

    if(d->address) address_free(hc, d->address);

    kfree(s);
    d->host_data = NULL;
}

static bool add_device(usb_device *d)
{
    ohci_controller *hc = of(d);
    device_state    *s  = kzalloc(sizeof(*s));

    if(!s) return false;

    d->host_data = s;
    d->address   = 0;

    // Endpoint 0 at the default address, 8 bytes a packet until the device descriptor says.
    usb_endpoint ep0 = {0, USB_ENDPOINT_CONTROL, 8, 0, 0};
    uint8_t      a   = address_alloc(hc);

    if(!a || !open_endpoint(hc, d, &s->endpoints[0], &ep0))
    {
        if(a) address_free(hc, a);

        kfree(s);
        d->host_data = NULL;
        return false;
    }

    usb_setup setup = {0, USB_REQUEST_SET_ADDRESS, a, 0, 0};

    if(control(d, &setup, NULL, USB_CONTROL_TIMEOUT) < 0)
    {
        klog("ohci", "%s: set address failed", d->name);
        address_free(hc, a);
        remove_device(d);
        return false;
    }

    delay(2);  // The device takes its address.

    d->address                  = a;
    s->endpoints[0].ed->control = (s->endpoints[0].ed->control & ~0x7FU) | a;
    return true;
}

static bool set_max_packet0(usb_device *d, uint16_t max_packet)
{
    device_state *s = d->host_data;
    ohci_ed      *e = s->endpoints[0].ed;

    e->control = (e->control & ~(0x7FFU << 16)) | (uint32_t)(max_packet & 0x7FF) << 16;
    return true;
}

/** Hubs need nothing of the controller: low speed packets through them get their preamble from the ED's speed. */
static bool set_hub(usb_device *d)
{
    (void)d;
    return true;
}

static bool configure_endpoint(usb_device *d, const usb_endpoint *e)
{
    ohci_controller *hc    = of(d);
    device_state    *s     = d->host_data;
    uint32_t         index = endpoint_index(e->address);

    if(!s || e->type == USB_ENDPOINT_CONTROL || index < 2) return false;

    close_endpoint(hc, &s->endpoints[index]);

    if(open_endpoint(hc, d, &s->endpoints[index], e)) return true;

    klog("ohci", "%s: no memory for endpoint %02x", d->name, e->address);
    return false;
}

// ----- Transfers

static int control(usb_device *d, const usb_setup *setup, void *data, uint32_t timeout)
{
    ohci_controller *hc     = of(d);
    device_state    *s      = d->host_data;
    uint16_t         length = setup->length;

    if(d->gone || !s || length > PAGE_SIZE) return -1;

    endpoint *ep = &s->endpoints[0];
    bool      in = setup->request_type & USB_TYPE_IN;

    // The setup packet at the start of the buffer, the data after it.
    uint32_t base = (uint32_t)ep->buffer_physical;

    base_memcpy(ep->buffer, setup, sizeof(*setup));

    if(!in && length) base_memcpy(ep->buffer + 64, data, length);

    td_spec  specs[3];
    uint32_t count = 0;

    specs[count++] = (td_spec){TD_SETUP | TD_DATA0 | TD_NO_INTERRUPT, base, 8};

    if(length)
        specs[count++] = (td_spec){(in ? TD_IN : TD_OUT) | TD_ROUNDING | TD_DATA1 | TD_NO_INTERRUPT, base + 64, length};

    specs[count++] = (td_spec){(length && in ? TD_OUT : TD_IN) | TD_DATA1, 0, 0};

    if(!queue(hc, ep, specs, count)) return -1;

    uint32_t moved;
    uint32_t code = wait_transfer(hc, ep, 1, &moved, timeout);

    if(code == CC_NOT_ACCESSED) return -2;
    if(code != CC_NO_ERROR || d->gone) return -1;
    if(!length) return 0;
    if(in && moved) base_memcpy(data, ep->buffer + 64, moved);

    return (int)moved;
}

static int transfer(usb_device *d, uint8_t address, void *data, uint32_t length, uint32_t timeout)
{
    ohci_controller *hc = of(d);
    device_state    *s  = d->host_data;

    if(d->gone || !s || !s->endpoints[endpoint_index(address)].used || s->endpoints[endpoint_index(address)].iso)
        return -1;

    endpoint *ep    = &s->endpoints[endpoint_index(address)];
    bool      in    = address & 0x80;
    uint32_t  moved = 0;

    if(ep->callback) return -1;  // Its reports go to the listener.

    // A descriptor going out moves 32 packets at most: QEMU's OHCI takes a descriptor's packets one at a time and
    // gives the controller up for dead past 33 of them in a frame, so that a write of more than 2 KiB ended it. A
    // real controller, which sends some 19 packets in a frame, loses little by it.
    uint32_t packet = ep->ed->control >> 16 & 0x7FF;
    uint32_t most   = in || !packet || OUT_PACKETS * packet > ep->buffer_size ? ep->buffer_size : OUT_PACKETS * packet;

    while(moved < length)
    {
        uint32_t part = length - moved < most ? length - moved : most;
        td_spec  spec = {(in ? TD_IN : TD_OUT) | TD_ROUNDING, (uint32_t)ep->buffer_physical, part};

        if(!in) base_memcpy(ep->buffer, (uint8_t *)data + moved, part);
        if(!queue(hc, ep, &spec, 1)) return -1;

        uint32_t got;
        uint32_t code = wait_transfer(hc, ep, 0, &got, timeout);

        if(code == CC_NOT_ACCESSED) return -2;
        if(code != CC_NO_ERROR || d->gone) return -1;
        if(in) base_memcpy((uint8_t *)data + moved, ep->buffer, got);

        moved += got;

        if(got < part) break;
    }

    return (int)moved;
}

static bool clear_halt(usb_device *d, uint8_t address)
{
    ohci_controller *hc    = of(d);
    device_state    *s     = d->host_data;
    uint32_t         index = endpoint_index(address);

    if(!s || !s->endpoints[index].used || index < 2) return s && index < 2;

    endpoint *ep = &s->endpoints[index];

    if(ep->iso) return true;  // Isochronous endpoints have no halt and no toggle.

    // The data toggle starts again at DATA0, here and in the device.
    ep->ed->control |= ED_SKIP;
    wait_frames(hc, 1);
    ep->ed->head = ep->ed->tail;
    ep->ed->control &= ~ED_SKIP;

    usb_setup setup = {USB_TYPE_ENDPOINT, USB_REQUEST_CLEAR_FEATURE, 0, address, 0};

    control(d, &setup, NULL, USB_CONTROL_TIMEOUT);
    return true;
}

static bool queue_report(ohci_controller *hc, endpoint *ep)
{
    td_spec spec = {TD_IN | TD_ROUNDING, (uint32_t)ep->buffer_physical, ep->length};

    return queue(hc, ep, &spec, 1);
}

static bool listen(usb_device *d, uint8_t address, uint16_t length, usb_report_callback callback, void *context_)
{
    ohci_controller *hc = of(d);
    device_state    *s  = d->host_data;

    // An IN endpoint other than 0, which nobody listens to yet.
    if(!s || !(address & 0x80) || !(address & 15) || !s->endpoints[endpoint_index(address)].used ||
       s->endpoints[endpoint_index(address)].callback || s->endpoints[endpoint_index(address)].iso || !length ||
       length > PAGE_SIZE)
        return false;

    endpoint *ep    = &s->endpoints[endpoint_index(address)];
    uint64_t  flags = cpu_save_flags_and_disable();
    bool      ok    = false;

    for(uint32_t i = 0; i < MAX_LISTENERS && !ok; i++)
        if(!hc->listeners[i])
        {
            ep->length       = length;
            ep->context      = context_;
            ep->callback     = callback;
            ep->errors       = 0;
            ok               = queue_report(hc, ep);
            hc->listeners[i] = ok ? ep : NULL;
        }

    cpu_restore_flags(flags);
    return ok;
}

/**
 * Stops listening to an endpoint: its transfer is taken back, the data toggle carrying on in its ED, and it is free
 * for transfers again.
 */
static void unlisten(usb_device *d, uint8_t address)
{
    ohci_controller *hc = of(d);
    device_state    *s  = d->host_data;

    if(!s || !s->endpoints[endpoint_index(address)].used || !s->endpoints[endpoint_index(address)].callback) return;

    endpoint *ep = &s->endpoints[endpoint_index(address)];

    stop_listening(hc, ep);
    cancel(hc, ep);
}

// ----- Polling

static void queue_port_work(ohci_controller *hc);

/** A listened endpoint's report has come, or its transfer failed: give it to the class driver, and ask again. */
static void poll_listener(ohci_controller *hc, endpoint *ep, uint32_t slot)
{
    if(!finished(ep)) return;

    uint32_t moved;
    uint32_t code = take_back(hc, ep, 0, &moved);

    if(code == CC_NO_ERROR)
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

    if(ep->callback && !queue_report(hc, ep))
    {
        hc->listeners[slot] = NULL;
        ep->callback        = NULL;
    }
}

static void poll(uint64_t ticks)
{
    (void)ticks;

    for(uint32_t i = 0; i < controller_count; i++)
    {
        ohci_controller *hc = &controllers[i];

        if(!hc->running) continue;

        uint32_t status = read32(hc, HC_INT_STATUS);

        if(status & INT_WDH) hc->hcca->done_head = 0;  // Completions are read from the EDs.

        if(status & INT_RHSC)
        {
            for(uint32_t port = 1; port <= hc->ports; port++)
                if(port_read(hc, port) & PORT_CHANGES) hc->port_changes |= 1U << port;

            queue_port_work(hc);
        }

        if(status & (INT_WDH | INT_RHSC | INT_SO | INT_SF | INT_RD | INT_FNO | INT_UE))
            write32(hc, HC_INT_STATUS, status & (INT_WDH | INT_RHSC | INT_SO | INT_SF | INT_RD | INT_FNO | INT_UE));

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

/** Resets a port and says whether a device is there, enabled; its speed goes to @p speed. */
static bool reset_port(ohci_controller *hc, uint32_t port, uint8_t *speed)
{
    if(!(port_read(hc, port) & PORT_CCS)) return false;

    // The controller holds the reset for 10 ms and enables the port. No deferred work runs from here to SET_ADDRESS:
    // nothing else may answer at the default address.
    port_write(hc, port, PORT_PRS);
    wait_register(hc, HC_RH_PORT + 4 * (port - 1), PORT_PRSC, PORT_PRSC, 100);
    port_write(hc, port, PORT_CHANGES);
    delay(10);  // Reset recovery.

    uint32_t status = port_read(hc, port);

    *speed = status & PORT_LSDA ? USB_SPEED_LOW : USB_SPEED_FULL;
    return (status & (PORT_CCS | PORT_PES)) == (PORT_CCS | PORT_PES);
}

static void root_port_changed(ohci_controller *hc, uint32_t port)
{
    uint32_t status = port_read(hc, port);

    port_write(hc, port, status & PORT_CHANGES);

    // Gone, replaced, or disabled by the controller: the device that was there is forgotten.
    if(hc->roots[port] && (!(status & PORT_CCS) || status & PORT_CSC || !(status & PORT_PES)))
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
    ohci_controller *hc = argument;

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

static void queue_port_work(ohci_controller *hc)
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

/** Takes the controller from SMM or from a firmware driver, leaving it in reset. */
static void take_ownership(ohci_controller *hc)
{
    uint32_t control_ = read32(hc, HC_CONTROL);

    if(control_ & CTL_IR)
    {
        write32(hc, HC_COMMAND, CMD_OCR);

        if(!wait_register(hc, HC_CONTROL, CTL_IR, 0, 1000))
        {
            klog("ohci", "the firmware does not let go of the controller");
            write32(hc, HC_CONTROL, read32(hc, HC_CONTROL) & ~CTL_IR);
        }
    }
    else if((control_ & CTL_HCFS) != CTL_RESET && (control_ & CTL_HCFS) != CTL_OPERATIONAL)
    {
        // A firmware driver left it suspended: resume it before the reset.
        write32(hc, HC_CONTROL, (control_ & ~CTL_HCFS) | CTL_RESUME);
        delay(20);
    }

    // No more keyboard emulation.
    if(read32(hc, HC_REVISION) & 0x100) write32(hc, HCE_CONTROL, 0);
}

static bool allocate_memory(ohci_controller *hc)
{
    hc->hcca = dma_alloc(1, &hc->hcca_physical);
    hc->pool = dma_alloc(POOL_PAGES, &hc->pool_physical);

    if(!hc->hcca || !hc->pool) return false;

    // The interrupt tree: frame n goes through node n mod 2^level of each level, down to the root, polled in every
    // frame.
    for(uint32_t level = 0; level < TREE_LEVELS; level++)
        for(uint32_t slot = 0; slot < 1U << level; slot++)
        {
            ohci_ed *node = cell_alloc(hc);

            node->control = ED_SKIP;
            node->next    = level ? physical_of(hc, hc->tree[tree_index(level - 1, slot % (1U << (level - 1)))]) : 0;
            hc->tree[tree_index(level, slot)] = node;
        }

    for(uint32_t frame = 0; frame < 32; frame++)
        hc->hcca->interrupt_table[frame] = physical_of(hc, hc->tree[tree_index(TREE_LEVELS - 1, frame)]);

    return true;
}

static bool start_controller(ohci_controller *hc)
{
    if(!allocate_memory(hc)) return false;

    take_ownership(hc);

    uint32_t interval = read32(hc, HC_FM_INTERVAL) & 0x3FFF;

    if(!interval) interval = 11999;

    write32(hc, HC_INT_DISABLE, INT_ALL);
    write32(hc, HC_COMMAND, CMD_HCR);

    if(!wait_register(hc, HC_COMMAND, CMD_HCR, 0, 10)) return false;

    // Suspended now: it must be operational within 2 ms.
    uint32_t largest = (interval - 210) * 6 / 7;

    write32(hc, HC_HCCA, (uint32_t)hc->hcca_physical);
    write32(hc, HC_CONTROL_HEAD, 0);
    write32(hc, HC_BULK_HEAD, 0);
    write32(hc, HC_FM_INTERVAL, ((read32(hc, HC_FM_INTERVAL) & 0x80000000U) ^ 0x80000000U) | largest << 16 | interval);
    write32(hc, HC_PERIODIC, interval * 9 / 10);
    write32(hc, HC_LS_THRESHOLD, 0x628);
    write32(hc, HC_INT_STATUS, INT_ALL);
    write32(hc, HC_CONTROL, CTL_CBSR_4 | CTL_PLE | CTL_IE | CTL_CLE | CTL_BLE | CTL_OPERATIONAL);

    // It counts frames once it runs.
    uint16_t frame = (uint16_t)read32(hc, HC_FM_NUMBER);

    delay(3);
    return (read32(hc, HC_CONTROL) & CTL_HCFS) == CTL_OPERATIONAL && (uint16_t)read32(hc, HC_FM_NUMBER) != frame;
}

static void power_ports(ohci_controller *hc)
{
    uint32_t descriptor = read32(hc, HC_RH_DESC_A);

    if(descriptor & RHA_NPS) return;

    write32(hc, HC_RH_STATUS, RHS_LPSC);

    if(descriptor & RHA_PSM)
        for(uint32_t port = 1; port <= hc->ports; port++) port_write(hc, port, PORT_PPS);

    timer_sleep((descriptor >> 24) * 2 + 20);
}

static void init_controller(const pci_device *pci)
{
    if(controller_count == MAX_CONTROLLERS) return;

    ohci_controller *hc = &controllers[controller_count];
    pci_bar          bar;

    if(!pci_read_bar(pci, 0, &bar) || bar.io) return;

    hc->pci       = pci;
    hc->host.ops  = &ops;
    hc->host.data = hc;
    base_snprintf(hc->host.name, sizeof(hc->host.name), "ohci%u", controller_count);
    pci_enable(pci);
    hc->regs = vmm_map_device(bar.address, bar.size < PAGE_SIZE ? PAGE_SIZE : bar.size, VMM_WRITE | VMM_UNCACHED);

    if(!hc->regs) return;

    controller_count++;

    if(!start_controller(hc))
    {
        klog("ohci", "controller %02x:%02x.%u does not start", pci->bus, pci->device, pci->function);
        return;
    }

    hc->ports   = read32(hc, HC_RH_DESC_A) & 0xFF;
    hc->running = true;

    if(hc->ports > MAX_PORTS) hc->ports = MAX_PORTS;

    uint32_t revision = read32(hc, HC_REVISION) & 0xFF;

    klog("ohci", "controller %02x:%02x.%u, OHCI %x.%x, %u ports, polled", pci->bus, pci->device, pci->function,
         revision >> 4, revision & 15, hc->ports);

    power_ports(hc);
    timer_sleep(100);

    for(uint32_t port = 1; port <= hc->ports; port++)
    {
        uint8_t speed;

        port_write(hc, port, PORT_CHANGES);

        if(port_read(hc, port) & PORT_CCS && reset_port(hc, port, &speed))
            hc->roots[port] = usb_enumerate(&hc->host, NULL, (uint8_t)port, speed);
    }

    // The changes the scan made, and any since.
    hc->ready = true;
    queue_port_work(hc);
}

void ohci_init(void)
{
    const pci_device *pci;

    for(uint32_t i = 0; (pci = pci_find_class(0x0C, 0x03, 0x10, i)); i++)
    {
        // The tick looks at the controllers from their first transfer on.
        if(!i) timer_on_tick(poll);

        init_controller(pci);
    }
}