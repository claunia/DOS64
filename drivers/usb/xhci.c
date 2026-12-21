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
 * @file xhci.c
 * @brief The xHCI (USB 3) host controller driver.
 *
 * Rings of TRBs for commands and transfers, one event ring with MSI or polling on the timer tick, the firmware's
 * handoff, and the root ports with hot-plugging. Transfers wait for their completion; interrupt IN endpoints, once
 * listened to, are queued again as each report arrives.
 */

#include <base/format.h>
#include <base/string.h>

#include "arch/cpu.h"
#include "arch/idt.h"
#include "bus/pci.h"
#include "core.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/timer.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "xhci.h"

#define MAX_CONTROLLERS 4
#define VECTOR_BASE     0x58      ///< MSI vectors, one per controller (D071).
#define RING_TRBS       256       ///< A page of TRBs, the last a link back to the first.
#define BULK_BYTES      0x10000   ///< A bulk endpoint's bounce buffer, and the most one TRB moves.
#define BULK_LARGE      0x100000  ///< Its bounce buffer once a transfer is longer, as a disk's are: 16 TRBs.

// Capability registers.
#define CAP_LENGTH     0x00
#define CAP_HCSPARAMS1 0x04
#define CAP_HCSPARAMS2 0x08
#define CAP_HCCPARAMS1 0x10
#define CAP_DBOFF      0x14
#define CAP_RTSOFF     0x18

// Operational registers.
#define OP_USBCMD   0x00
#define OP_USBSTS   0x04
#define OP_PAGESIZE 0x08
#define OP_CRCR     0x18
#define CRCR_CA     0x04  ///< Command Abort.
#define CRCR_CRR    0x08  ///< Command Ring Running.
#define OP_DCBAAP   0x30
#define OP_CONFIG   0x38
#define OP_PORTSC   0x400  ///< And 0x10 more for each port after the first.

#define CMD_RUN       0x01
#define CMD_RESET     0x02
#define CMD_INTE      0x04
#define STS_HALTED    0x001
#define STS_EINT      0x008
#define STS_NOT_READY 0x800

// Interrupter 0, in the runtime registers.
#define RT_IMAN   0x20
#define RT_IMOD   0x24
#define RT_ERSTSZ 0x28
#define RT_ERSTBA 0x30
#define RT_ERDP   0x38
#define ERDP_BUSY 0x08

// Ports.
#define PORT_CCS     (1U << 0)
#define PORT_PED     (1U << 1)
#define PORT_PR      (1U << 4)
#define PORT_PP      (1U << 9)
#define PORT_WPR     (1U << 31)
#define PORT_CHANGES 0x00FE0000U  ///< CSC PEC WRC OCC PRC PLC CEC: written as 1 to clear.
#define PORT_PRC     (1U << 21)
#define PORT_WRC     (1U << 19)

// Port link states (PORTSC bits 5-8) that a USB 3 port leaves only by a warm reset.
#define LINK_INACTIVE   6
#define LINK_COMPLIANCE 10

// TRB types and flags.
#define TRB_NORMAL         1
#define TRB_SETUP          2
#define TRB_DATA           3
#define TRB_STATUS         4
#define TRB_LINK           6
#define TRB_ENABLE_SLOT    9
#define TRB_DISABLE_SLOT   10
#define TRB_ADDRESS_DEVICE 11
#define TRB_CONFIGURE_EP   12
#define TRB_EVALUATE       13
#define TRB_RESET_EP       14
#define TRB_STOP_EP        15
#define TRB_SET_DEQUEUE    16
#define TRB_TRANSFER_EVENT 32
#define TRB_COMMAND_EVENT  33
#define TRB_PORT_EVENT     34

#define TRB_CYCLE  (1U << 0)
#define TRB_TOGGLE (1U << 1)
#define TRB_ISP    (1U << 2)
#define TRB_CHAIN  (1U << 4)
#define TRB_IOC    (1U << 5)
#define TRB_IDT    (1U << 6)
#define TRB_IN     (1U << 16)

// Completion codes.
#define CC_SUCCESS 1
#define CC_STALL   6
#define CC_STOPPED 26  ///< And 27: the endpoint was stopped by a command, not an error.
#define CC_SHORT   13

typedef struct
{
    uint64_t parameter;
    uint32_t status;
    uint32_t control;
} trb;

typedef struct
{
    trb     *trbs;
    uint64_t physical;
    uint32_t enqueue;
    uint32_t cycle;
} ring;

typedef struct
{
    bool     used;
    ring     ring;
    uint8_t  type;  ///< USB_ENDPOINT_*.
    uint16_t max_packet;

    // A transfer being waited for.
    volatile bool     done;
    volatile uint32_t code;
    volatile uint32_t short_residual;
    volatile uint64_t last;
    bool              timeouts_logged;  ///< A timed-out transfer was logged: the next ones are not.

    // A bulk transfer's TRBs, chained: where the first is on the ring, how many, and the bytes they move.
    uint32_t          td_first;
    volatile uint32_t td_trbs;  ///< Zero when no bulk transfer is waited for.
    uint32_t          td_bytes;
    bool              grown;  ///< The larger bounce buffer was asked for.

    // Its bounce buffer.
    uint8_t *buffer;
    uint64_t buffer_physical;
    uint32_t buffer_size;

    // Listening: each report goes to the callback, and the transfer is queued again.
    usb_report_callback callback;
    void               *context;
    uint16_t            length;
    volatile uint8_t    failed_code;  ///< A report ended in this error: the endpoint waits for restart_listeners.
    uint16_t            restarts;
} endpoint;

typedef struct
{
    usb_device *device;
    uint8_t    *output, *input;
    uint64_t    output_physical, input_physical;
    endpoint    endpoints[32];  ///< By device context index: 1 is endpoint 0.
} slot_state;

typedef struct
{
    usb_host          host;
    const pci_device *pci;
    uint8_t           index;
    volatile uint8_t *cap, *op, *rt, *db;
    uint32_t          max_slots, max_ports, context_size;
    bool              ac64, msi;
    const char       *interrupts;  ///< "MSI-X" or "MSI", NULL when polled.

    uint64_t *dcbaa;
    ring      commands;

    trb     *events;
    uint64_t events_physical;
    uint32_t event_dequeue, event_cycle;
    bool     in_events;

    volatile bool     command_done;
    bool              commands_dead; /**< The command ring did not stop after an abort: no more commands. */
    volatile uint32_t command_code;
    volatile uint8_t  command_slot;
    volatile uint64_t command_trb;

    slot_state    *slots[256];
    uint8_t        port_major[256];  ///< USB 2 or 3, by port from 1.
    usb_device    *roots[256];
    usb_port_retry retries[256];

    volatile uint32_t port_changes[8];  ///< Ports with a change to look at, a bit each.
    volatile bool     port_work_queued;
    volatile bool     listeners_queued;  ///< restart_listeners is queued.
    bool              ready;             ///< The first scan of the ports is done: changes are looked at as they come.
    bool              in_port_work;      ///< Waits run pending work: the port work must not run inside itself.
} xhci_controller;

static xhci_controller controllers[MAX_CONTROLLERS];
static uint32_t        controller_count;

static xhci_controller *of(const usb_device *d) { return d->host->data; }

// ----- Registers

static uint32_t read32(volatile uint8_t *base, uint32_t reg) { return *(volatile uint32_t *)(base + reg); }

static void write32(volatile uint8_t *base, uint32_t reg, uint32_t value)
{ *(volatile uint32_t *)(base + reg) = value; }

static void write64(volatile uint8_t *base, uint32_t reg, uint64_t value)
{
    write32(base, reg, (uint32_t)value);
    write32(base, reg + 4, (uint32_t)(value >> 32));
}

static uint32_t port_read(xhci_controller *hc, uint32_t port) { return read32(hc->op, OP_PORTSC + 0x10 * (port - 1)); }

/** Writes a port's status and control, keeping it enabled and clearing only the changes in @p clear. */
static void port_write(xhci_controller *hc, uint32_t port, uint32_t set, uint32_t clear)
{
    uint32_t value = port_read(hc, port) & ~(PORT_PED | PORT_CHANGES);

    write32(hc->op, OP_PORTSC + 0x10 * (port - 1), value | set | (clear & PORT_CHANGES));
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

static void process_events(xhci_controller *hc);

/**
 * Waits for a flag that an event sets, looking at the event ring itself meanwhile. The controller holds its
 * interrupts back for a while after each one (interrupt moderation), so a transfer that ends right after another,
 * as each of the three of a disk's command does, would wait for that time to pass: a real disk on USB 3 took 3.4 ms
 * for a small read.
 */
static bool wait_flag(xhci_controller *hc, volatile bool *flag, uint32_t milliseconds)
{
    uint64_t until = timer_ticks() + milliseconds;

    while(!*flag)
    {
        if(timer_ticks() >= until) return false;

        uint64_t flags = cpu_save_flags_and_disable();

        process_events(hc);
        cpu_restore_flags(flags);
        cpu_pause();
    }

    return true;
}

// ----- Memory the controller reads and writes

static void *dma_alloc(xhci_controller *hc, uint64_t pages, uint64_t alignment, uint64_t *physical)
{
    uint64_t page = pmm_alloc_constrained(pages, alignment, hc->ac64 ? 0 : 0x100000000ULL);

    if(!page) return NULL;

    void *memory = phys_to_virt(page);

    base_memset(memory, 0, pages * PAGE_SIZE);
    *physical = page;
    return memory;
}

static bool ring_init(xhci_controller *hc, ring *r)
{
    r->trbs    = dma_alloc(hc, 1, PAGE_SIZE, &r->physical);
    r->enqueue = 0;
    r->cycle   = 1;
    return r->trbs != NULL;
}

/** Puts a TRB on a ring, its cycle bit last; returns its address, as events name it. */
static uint64_t enqueue(ring *r, uint64_t parameter, uint32_t status, uint32_t control)
{
    trb     *t  = &r->trbs[r->enqueue];
    uint64_t at = r->physical + r->enqueue * sizeof(trb);

    t->parameter = parameter;
    t->status    = status;
    __sync_synchronize();
    t->control = (control & ~TRB_CYCLE) | r->cycle;

    if(++r->enqueue == RING_TRBS - 1)
    {
        trb *link = &r->trbs[RING_TRBS - 1];

        link->parameter = r->physical;
        link->status    = 0;
        __sync_synchronize();
        link->control = TRB_LINK << 10 | TRB_TOGGLE | (control & TRB_CHAIN) | r->cycle;
        r->enqueue    = 0;
        r->cycle ^= 1;
    }

    return at;
}

static void doorbell(xhci_controller *hc, uint32_t slot, uint32_t target)
{
    __sync_synchronize();
    write32(hc->db, slot * 4, target);
}

// ----- Events

static void transfer_event(endpoint *ep, uint32_t code, uint32_t residual, uint64_t at)
{
    if(ep->callback)
    {
        // A report: give it to the class driver, and ask for the next.
        if(code == CC_SUCCESS || code == CC_SHORT) ep->callback(ep->context, ep->buffer, ep->length - residual);

        if(code == CC_SUCCESS || code == CC_SHORT)
            ep->last = enqueue(&ep->ring, ep->buffer_physical, ep->length, TRB_NORMAL << 10 | TRB_IOC | TRB_ISP);
        else if(code != CC_STOPPED && code != CC_STOPPED + 1)
            ep->failed_code = (uint8_t)code;

        return;
    }

    // A bulk transfer of chained TRBs: only its last TRB tells of success, any of them of a short packet, which ends
    // the transfer with that TRB's rest and the later TRBs' bytes left. Events of TRBs that are not this transfer's
    // come from an earlier one, as the last TRB's after a short packet does on some controllers.
    if(ep->td_trbs && (code == CC_SUCCESS || code == CC_SHORT))
    {
        uint64_t index = (at - ep->ring.physical) / sizeof(trb);
        uint32_t nth   = (uint32_t)((index + RING_TRBS - 1 - ep->td_first) % (RING_TRBS - 1));

        if(at < ep->ring.physical || index >= RING_TRBS - 1 || nth >= ep->td_trbs) return;
        if(code == CC_SUCCESS && nth != ep->td_trbs - 1) return;

        uint32_t through = (nth + 1) * BULK_BYTES;

        if(code == CC_SHORT) ep->short_residual = residual + (ep->td_bytes > through ? ep->td_bytes - through : 0);

        ep->td_trbs = 0;
        ep->code    = code;
        ep->done    = true;
        return;
    }

    ep->td_trbs = 0;

    // A short packet before the last TRB: note what was left, and wait for the last.
    if(code == CC_SHORT && at != ep->last)
    {
        ep->short_residual = residual;
        return;
    }

    if(code == CC_SHORT) ep->short_residual = residual;

    ep->code = code;
    ep->done = true;
}

static void queue_port_work(xhci_controller *hc);
static void restart_listeners(void *argument);

static void process_events(xhci_controller *hc)
{
    if(hc->in_events || !hc->events) return;

    hc->in_events = true;

    for(;;)
    {
        volatile trb *e       = &hc->events[hc->event_dequeue];
        uint32_t      control = e->control;

        if((control & TRB_CYCLE) != hc->event_cycle) break;

        uint32_t type = control >> 10 & 63;

        if(type == TRB_COMMAND_EVENT && e->parameter == hc->command_trb)
        {
            hc->command_code = e->status >> 24;
            hc->command_slot = (uint8_t)(control >> 24);
            hc->command_done = true;
        }
        else if(type == TRB_TRANSFER_EVENT)
        {
            uint8_t     slot = (uint8_t)(control >> 24), index = control >> 16 & 31;
            slot_state *s = hc->slots[slot];

            if(s && s->endpoints[index].used)
            {
                endpoint *ep = &s->endpoints[index];

                transfer_event(ep, e->status >> 24, e->status & 0xFFFFFF, e->parameter);

                // Listening endpoints ring their own doorbell; one that failed is restarted outside the interrupt.
                if(ep->callback && !ep->failed_code)
                    doorbell(hc, slot, index);
                else if(ep->callback && !hc->listeners_queued)
                    hc->listeners_queued = work_defer(restart_listeners, hc);
            }
        }
        else if(type == TRB_PORT_EVENT)
        {
            uint32_t port = (uint32_t)(e->parameter >> 24 & 0xFF);

            if(port && port <= hc->max_ports)
            {
                hc->port_changes[port / 32] |= 1U << (port % 32);
                queue_port_work(hc);
            }
        }

        if(++hc->event_dequeue == RING_TRBS)
        {
            hc->event_dequeue = 0;
            hc->event_cycle ^= 1;
        }
    }

    write64(hc->rt, RT_ERDP, (hc->events_physical + hc->event_dequeue * sizeof(trb)) | ERDP_BUSY);
    hc->in_events = false;
}

static void interrupt(interrupt_frame *frame)
{
    xhci_controller *hc = &controllers[frame->vector - VECTOR_BASE];

    write32(hc->op, OP_USBSTS, STS_EINT);
    write32(hc->rt, RT_IMAN, 3);
    process_events(hc);
}

/** Without MSI, events are looked for on each timer tick. */
static void poll(uint64_t ticks)
{
    (void)ticks;

    for(uint32_t i = 0; i < controller_count; i++)
        if(!controllers[i].msi) process_events(&controllers[i]);
}

// ----- Commands

/**
 * Runs a command and waits for it; returns its completion code, 0 when it timed out. A command the controller does not
 * finish in 5 seconds, as Linux waits, is aborted: the ring runs its commands in order, and every command after it
 * would wait behind it. The next doorbell starts the ring again after it. The abort writes only the low half of CRCR:
 * on some controllers a write of the high half after it moves the ring pointer (Linux commit ff0e50d3564f). A ring that
 * does not stop takes no more commands, so that the controller cannot hold up the rest of the system.
 */
static uint32_t command(xhci_controller *hc, uint64_t parameter, uint32_t control)
{
    if(hc->commands_dead) return 0;

    hc->command_done = false;
    hc->command_trb  = enqueue(&hc->commands, parameter, 0, control);
    doorbell(hc, 0, 0);

    if(!wait_flag(hc, &hc->command_done, 5000))
    {
        klog("xhci", "%s: command %u timed out, aborted", hc->host.name, control >> 10 & 63);
        write32(hc->op, OP_CRCR, CRCR_CA);

        if(!wait_register(hc->op, OP_CRCR, CRCR_CRR, 0, 5000))
        {
            klog("xhci", "%s: the command ring does not stop, no more commands", hc->host.name);
            hc->commands_dead = true;
        }

        return 0;
    }

    return hc->command_code;
}

static uint8_t *context(xhci_controller *hc, uint8_t *base, uint32_t index) { return base + index * hc->context_size; }

/** A slot for a new device (Enable Slot), with its contexts. 0 when the controller has none left. */
static uint8_t enable_slot(xhci_controller *hc)
{
    if(command(hc, 0, TRB_ENABLE_SLOT << 10) != CC_SUCCESS) return 0;

    uint8_t     slot = hc->command_slot;
    slot_state *s    = kzalloc(sizeof(*s));

    if(!s) return 0;

    s->output = dma_alloc(hc, 1, PAGE_SIZE, &s->output_physical);
    s->input  = dma_alloc(hc, 1, PAGE_SIZE, &s->input_physical);

    if(!s->output || !s->input)
    {
        kfree(s);
        return 0;
    }

    hc->slots[slot] = s;
    hc->dcbaa[slot] = s->output_physical;
    return slot;
}

static void free_endpoint(endpoint *ep)
{
    if(ep->ring.trbs) pmm_free(ep->ring.physical, 1);
    if(ep->buffer) pmm_free(ep->buffer_physical, (ep->buffer_size + PAGE_SIZE - 1) / PAGE_SIZE);

    base_memset(ep, 0, sizeof(*ep));
}

static void remove_device(usb_device *d)
{
    xhci_controller *hc = of(d);
    slot_state      *s  = hc->slots[d->address];

    command(hc, 0, TRB_DISABLE_SLOT << 10 | (uint32_t)d->address << 24);

    if(!s) return;

    hc->slots[d->address] = NULL;
    hc->dcbaa[d->address] = 0;

    for(int i = 0; i < 32; i++) free_endpoint(&s->endpoints[i]);

    pmm_free(s->output_physical, 1);
    pmm_free(s->input_physical, 1);
    kfree(s);
}

/** Endpoint 0's packet size before the device says, by speed. */
/** Endpoint 0's packet size before the device descriptor says it: full speed guesses 64, as Linux does. */
static uint16_t default_packet0(uint8_t speed)
{ return usb_speed_super(speed) ? 512 : speed == USB_SPEED_LOW ? 8 : 64; }

/** Waits without running deferred work: while a device answers at address 0, no other port may be reset. */
static void spin(uint32_t milliseconds)
{
    uint64_t until = timer_ticks() + milliseconds;

    while(timer_ticks() < until) cpu_pause();
}

static bool endpoint_init(xhci_controller *hc, endpoint *ep, uint32_t buffer_size)
{
    if(!ring_init(hc, &ep->ring)) return false;

    ep->buffer_size = buffer_size;
    ep->buffer      = dma_alloc(hc, (buffer_size + PAGE_SIZE - 1) / PAGE_SIZE,
                                buffer_size > PAGE_SIZE ? BULK_BYTES : PAGE_SIZE, &ep->buffer_physical);
    ep->used        = ep->buffer != NULL;
    return ep->used;
}

static int control(usb_device *d, const usb_setup *setup, void *data, uint32_t timeout);

/** Address Device: the input context for the slot and endpoint 0, whose ring goes on where it is now. */
static uint32_t address_device(xhci_controller *hc, usb_device *d, bool block_set_address)
{
    slot_state *s  = hc->slots[d->address];
    endpoint   *ep = &s->endpoints[1];

    base_memset(s->input, 0, PAGE_SIZE);

    uint32_t *control = (uint32_t *)context(hc, s->input, 0);
    uint32_t *slot    = (uint32_t *)context(hc, s->input, 1);
    uint32_t *ep0     = (uint32_t *)context(hc, s->input, 2);
    uint64_t  dequeue = ep->ring.physical + ep->ring.enqueue * sizeof(trb);

    control[1] = 3;  // Add the slot and endpoint 0.
    slot[0]    = (d->route & 0xFFFFF) | (uint32_t)d->speed << 20 | 1U << 27;
    slot[1]    = (uint32_t)d->root_port << 16;
    slot[2]    = (d->tt_hub ? d->tt_hub->address : 0) | (uint32_t)d->tt_port << 8;
    ep0[1]     = 3U << 1 | 4U << 3 | (uint32_t)ep->max_packet << 16;  // CErr 3, control.
    ep0[2]     = (uint32_t)dequeue | ep->ring.cycle;
    ep0[3]     = (uint32_t)(dequeue >> 32);
    ep0[4]     = 8;

    return command(hc, s->input_physical,
                   TRB_ADDRESS_DEVICE << 10 | (block_set_address ? 1U << 9 : 0) | (uint32_t)d->address << 24);
}

/**
 * A slot and an address for a new device, the way Windows and Linux do it: endpoint 0 is first set up without
 * SET_ADDRESS (Address Device with BSR), the first 64 bytes of the device descriptor are asked for at the default
 * address, and only then does the device get its address. Some devices answer nothing else first: they time out a
 * request that comes after a SET_ADDRESS sent straight after their reset.
 */
static bool add_device(usb_device *d)
{
    xhci_controller *hc = of(d);

    d->address = enable_slot(hc);

    if(!d->address) return false;

    slot_state *s  = hc->slots[d->address];
    endpoint   *ep = &s->endpoints[1];

    s->device    = d;
    d->host_data = s;

    if(!endpoint_init(hc, ep, PAGE_SIZE)) return false;

    ep->type       = USB_ENDPOINT_CONTROL;
    ep->max_packet = default_packet0(d->speed);

    uint32_t code = address_device(hc, d, true);

    if(code == CC_SUCCESS)
    {
        uint8_t   descriptor[64];
        usb_setup setup = {USB_TYPE_IN, USB_REQUEST_GET_DESCRIPTOR, USB_DESCRIPTOR_DEVICE << 8, 0, sizeof(descriptor)};
        int       got   = -1;

        for(int attempt = 0; attempt < 3 && got < 8; attempt++)
        {
            if(attempt) spin(10);

            got = control(d, &setup, descriptor, USB_CONTROL_TIMEOUT);
        }

        // Endpoint 0's packet size, as the device gives it; SuperSpeed's is fixed.
        uint8_t max_packet = got >= 8 ? descriptor[7] : 0;

        if(!usb_speed_super(d->speed) && (max_packet == 8 || max_packet == 16 || max_packet == 32 || max_packet == 64))
            ep->max_packet = max_packet;
    }
    else
        klog("xhci", "%s: address device without SET_ADDRESS failed (%u)", d->name, code);

    // The device's address; the slot goes from the default state to the addressed one.
    code = address_device(hc, d, false);

    if(code != CC_SUCCESS) klog("xhci", "%s: address device failed (%u)", d->name, code);

    return code == CC_SUCCESS;
}

static bool set_max_packet0(usb_device *d, uint16_t max_packet)
{
    xhci_controller *hc = of(d);
    slot_state      *s  = hc->slots[d->address];

    s->endpoints[1].max_packet = max_packet;
    base_memset(s->input, 0, PAGE_SIZE);
    ((uint32_t *)context(hc, s->input, 0))[1] = 2;  // Evaluate endpoint 0.
    base_memcpy(context(hc, s->input, 2), context(hc, s->output, 1), hc->context_size);

    uint32_t *ep0 = (uint32_t *)context(hc, s->input, 2);

    ep0[1] = (ep0[1] & 0xFFFF) | (uint32_t)max_packet << 16;
    return command(hc, s->input_physical, TRB_EVALUATE << 10 | (uint32_t)d->address << 24) == CC_SUCCESS;
}

/** Puts the slot context the device has now in the input context, for commands that change it. */
static uint32_t *copy_slot_context(xhci_controller *hc, slot_state *s)
{
    base_memset(s->input, 0, PAGE_SIZE);
    base_memcpy(context(hc, s->input, 1), context(hc, s->output, 0), hc->context_size);

    uint32_t *slot = (uint32_t *)context(hc, s->input, 1);

    slot[3] = 0;  // The address and state are the controller's.
    return slot;
}

static bool set_hub(usb_device *d)
{
    xhci_controller *hc   = of(d);
    slot_state      *s    = hc->slots[d->address];
    uint32_t        *slot = copy_slot_context(hc, s);

    ((uint32_t *)context(hc, s->input, 0))[1] = 1;
    slot[0] |= 1U << 26 | (d->multi_tt ? 1U << 25 : 0);
    slot[1] = (slot[1] & 0x00FFFFFF) | (uint32_t)d->hub_ports << 24;
    slot[2] = (slot[2] & ~(3U << 16)) | (uint32_t)(d->tt_think_time & 3) << 16;
    return command(hc, s->input_physical, TRB_CONFIGURE_EP << 10 | (uint32_t)d->address << 24) == CC_SUCCESS;
}

/** The device context index of an endpoint address: endpoint 0 is 1, n OUT is 2n, n IN is 2n + 1. */
static uint32_t endpoint_index(uint8_t address) { return (address & 15) * 2 + (address & 0x80 ? 1 : 0); }

/** xHCI's interval exponent (2^n * 125 us) for an endpoint's bInterval. */
static uint32_t interval_exponent(const usb_device *d, const usb_endpoint *e)
{
    if(d->speed == USB_SPEED_HIGH || usb_speed_super(d->speed)) return e->interval ? e->interval - 1u : 0;

    // Full and low speed: milliseconds; the largest power of two of 125 us within it.
    uint32_t frames = e->interval ? e->interval : 1, n = 3;

    while(n < 10 && (1U << (n + 1)) <= frames * 8) n++;

    return n;
}

static bool configure_endpoint(usb_device *d, const usb_endpoint *e)
{
    xhci_controller *hc    = of(d);
    slot_state      *s     = hc->slots[d->address];
    uint32_t         index = endpoint_index(e->address);
    endpoint        *ep    = &s->endpoints[index];

    if(e->type == USB_ENDPOINT_ISOCHRONOUS || index < 2) return false;

    if(ep->used) free_endpoint(ep);
    if(!endpoint_init(hc, ep, e->type == USB_ENDPOINT_BULK ? BULK_BYTES : PAGE_SIZE)) return false;

    ep->type       = e->type;
    ep->max_packet = e->max_packet & 0x7FF;

    uint32_t *slot    = copy_slot_context(hc, s);
    uint32_t  entries = slot[0] >> 27;

    if(index > entries) slot[0] = (slot[0] & 0x07FFFFFF) | index << 27;

    ((uint32_t *)context(hc, s->input, 0))[1] = 1U | 1U << index;

    uint32_t *c    = (uint32_t *)context(hc, s->input, index + 1);
    bool      in   = e->address & 0x80;
    uint32_t  type = e->type == USB_ENDPOINT_BULK ? (in ? 6 : 2) : (in ? 7 : 3);
    uint32_t  esit = e->type == USB_ENDPOINT_INTERRUPT ? ep->max_packet : 0;

    c[0] = e->type == USB_ENDPOINT_INTERRUPT ? interval_exponent(d, e) << 16 : 0;
    c[1] = 3U << 1 | type << 3 | (uint32_t)e->max_burst << 8 | (uint32_t)ep->max_packet << 16;
    c[2] = (uint32_t)ep->ring.physical | 1;
    c[3] = (uint32_t)(ep->ring.physical >> 32);
    c[4] = (e->type == USB_ENDPOINT_INTERRUPT ? ep->max_packet : 3072) | esit << 16;

    uint32_t code = command(hc, s->input_physical, TRB_CONFIGURE_EP << 10 | (uint32_t)d->address << 24);

    if(code != CC_SUCCESS)
    {
        klog("xhci", "%s: configure endpoint %02x failed (%u)", d->name, e->address, code);
        free_endpoint(ep);
        return false;
    }

    return true;
}

// ----- Transfers

/**
 * After a transfer timed out: stops the endpoint and moves its ring past the transfer's TRBs, as Linux does. A transfer
 * left on the ring would stay ahead of every later one, and each of those would time out too.
 */
static void cancel_transfer(usb_device *d, endpoint *ep, uint32_t index)
{
    xhci_controller *hc = of(d);

    if(!ep->timeouts_logged)
    {
        // The device context's index: endpoint number times two, plus one for IN; 1 is endpoint 0.
        klog("xhci", "%s: transfer on endpoint %u %s timed out, cancelled; later timeouts on it are not logged",
             d->name, index / 2,
             index == 1  ? "(control)"
             : index & 1 ? "IN"
                         : "OUT");
        ep->timeouts_logged = true;
    }

    command(hc, 0, TRB_STOP_EP << 10 | index << 16 | (uint32_t)d->address << 24);

    uint64_t dequeue = ep->ring.physical + ep->ring.enqueue * sizeof(trb);

    command(hc, dequeue | ep->ring.cycle, TRB_SET_DEQUEUE << 10 | index << 16 | (uint32_t)d->address << 24);
}

/** Waits for an endpoint's transfer; the bytes it moved of @p length, or -1, or -2 on a timeout. */
static int finish(usb_device *d, endpoint *ep, uint32_t index, uint32_t length, uint32_t timeout)
{
    if(!wait_flag(of(d), &ep->done, timeout))
    {
        if(!d->gone) cancel_transfer(d, ep, index);

        return -2;
    }
    if(d->gone || (ep->code != CC_SUCCESS && ep->code != CC_SHORT)) return -1;

    return (int)(length - (ep->short_residual < length ? ep->short_residual : length));
}

static bool clear_halt(usb_device *d, uint8_t address);

static int control(usb_device *d, const usb_setup *setup, void *data, uint32_t timeout)
{
    xhci_controller *hc     = of(d);
    slot_state      *s      = d->gone ? NULL : hc->slots[d->address];
    uint16_t         length = setup->length;

    if(!s || length > PAGE_SIZE) return -1;

    endpoint *ep = &s->endpoints[1];
    bool      in = setup->request_type & USB_TYPE_IN;
    uint64_t  packet;

    base_memcpy(&packet, setup, sizeof(packet));

    if(!in && length) base_memcpy(ep->buffer, data, length);

    ep->done           = false;
    ep->short_residual = 0;

    uint32_t transfer_type = length ? (in ? 3 : 2) : 0;

    // The last TRB's address is known before the first is queued: the status stage follows the others.
    enqueue(&ep->ring, packet, 8, TRB_SETUP << 10 | TRB_IDT | transfer_type << 16);

    if(length) enqueue(&ep->ring, ep->buffer_physical, length, TRB_DATA << 10 | TRB_ISP | (in ? TRB_IN : 0));

    ep->last = ep->ring.physical + ep->ring.enqueue * sizeof(trb);
    enqueue(&ep->ring, 0, 0, TRB_STATUS << 10 | TRB_IOC | (length && in ? 0 : TRB_IN));
    doorbell(hc, d->address, 1);

    int moved = finish(d, ep, 1, length, timeout);

    if(moved == -1 && ep->code == CC_STALL) clear_halt(d, 0);
    if(moved > 0 && in) base_memcpy(data, ep->buffer, (size_t)moved);

    return moved;
}

/**
 * Gives a bulk endpoint the larger bounce buffer, once, when a transfer is longer than the one it has: a disk's
 * megabyte then is one transfer, not sixteen with a wait after each. Without the memory it keeps what it has.
 */
static void grow_buffer(xhci_controller *hc, endpoint *ep)
{
    if(ep->grown || ep->type != USB_ENDPOINT_BULK || ep->buffer_size >= BULK_LARGE) return;

    ep->grown = true;

    uint64_t physical;
    uint8_t *buffer = dma_alloc(hc, BULK_LARGE / PAGE_SIZE, BULK_BYTES, &physical);

    if(!buffer) return;

    pmm_free(ep->buffer_physical, (ep->buffer_size + PAGE_SIZE - 1) / PAGE_SIZE);
    ep->buffer          = buffer;
    ep->buffer_physical = physical;
    ep->buffer_size     = BULK_LARGE;
}

static int transfer(usb_device *d, uint8_t address, void *data, uint32_t length, uint32_t timeout)
{
    xhci_controller *hc    = of(d);
    slot_state      *s     = d->gone ? NULL : hc->slots[d->address];
    uint32_t         index = endpoint_index(address);

    if(!s || !s->endpoints[index].used) return -1;

    endpoint *ep    = &s->endpoints[index];
    bool      in    = address & 0x80;
    uint32_t  moved = 0;

    if(length > ep->buffer_size) grow_buffer(hc, ep);

    while(moved < length)
    {
        uint32_t part = length - moved < ep->buffer_size ? length - moved : ep->buffer_size;

        if(!in) base_memcpy(ep->buffer, (uint8_t *)data + moved, part);

        // One transfer of chained TRBs, each of 64 KiB at most, with an event after the last or at a short packet.
        // Each TRB says how many packets follow it, 31 at most.
        uint32_t packet  = ep->max_packet ? ep->max_packet : 1;
        uint32_t packets = (part + packet - 1) / packet;

        ep->done           = false;
        ep->short_residual = 0;
        ep->td_first       = ep->ring.enqueue;
        ep->td_bytes       = part;
        ep->td_trbs        = (part + BULK_BYTES - 1) / BULK_BYTES;

        for(uint32_t at = 0; at < part; at += BULK_BYTES)
        {
            bool     final = part - at <= BULK_BYTES;
            uint32_t bytes = final ? part - at : BULK_BYTES;
            uint32_t after = final ? 0 : packets - (at + bytes) / packet;

            if(after > 31) after = 31;

            ep->last = ep->ring.physical + ep->ring.enqueue * sizeof(trb);
            enqueue(&ep->ring, ep->buffer_physical + at, bytes | after << 17,
                    TRB_NORMAL << 10 | TRB_ISP | (final ? TRB_IOC : TRB_CHAIN));
        }

        doorbell(hc, d->address, index);

        int got = finish(d, ep, index, part, timeout);

        if(got < 0) return got;
        if(in) base_memcpy((uint8_t *)data + moved, ep->buffer, (size_t)got);

        moved += (uint32_t)got;

        if((uint32_t)got < part) break;
    }

    return (int)moved;
}

static bool clear_halt(usb_device *d, uint8_t address)
{
    xhci_controller *hc    = of(d);
    slot_state      *s     = hc->slots[d->address];
    uint32_t         index = endpoint_index(address);

    if(!s || !s->endpoints[index].used) return false;

    endpoint *ep = &s->endpoints[index];

    command(hc, 0, TRB_RESET_EP << 10 | index << 16 | (uint32_t)d->address << 24);

    uint64_t dequeue = ep->ring.physical + ep->ring.enqueue * sizeof(trb);

    command(hc, dequeue | ep->ring.cycle, TRB_SET_DEQUEUE << 10 | index << 16 | (uint32_t)d->address << 24);

    if(index > 1)
    {
        usb_setup setup = {USB_TYPE_ENDPOINT, USB_REQUEST_CLEAR_FEATURE, 0, address, 0};

        control(d, &setup, NULL, USB_CONTROL_TIMEOUT);
    }

    return true;
}

/**
 * Restarts the report endpoints whose last transfer failed, as Linux resubmits an interrupt URB: a transaction error
 * halts the endpoint, which is reset and moved past the failed TRB before the next transfer is queued. A full or low
 * speed device behind a high speed hub sees such errors now and then; without this a mouse stops at its first one.
 */
static void restart_listeners(void *argument)
{
    xhci_controller *hc = argument;

    hc->listeners_queued = false;

    for(uint32_t slot = 1; slot <= hc->max_slots && slot < 256; slot++)
    {
        slot_state *s = hc->slots[slot];

        if(!s || !s->device || s->device->gone) continue;

        for(uint32_t index = 2; index < 32; index++)
        {
            endpoint *ep   = &s->endpoints[index];
            uint8_t   code = ep->failed_code;

            if(!ep->used || !ep->callback || !code) continue;

            ep->failed_code = 0;

            if(ep->restarts < 4)
                klog("xhci", "%s: report on endpoint %u failed (%u), restarted", s->device->name, index, code);

            if(++ep->restarts == 1000)
            {
                klog("xhci", "%s: report endpoint %u keeps failing, given up", s->device->name, index);
                continue;
            }

            if(ep->restarts > 1000) continue;

            command(hc, 0, TRB_RESET_EP << 10 | index << 16 | slot << 24);
            command(hc, (ep->ring.physical + ep->ring.enqueue * sizeof(trb)) | ep->ring.cycle,
                    TRB_SET_DEQUEUE << 10 | index << 16 | slot << 24);

            uint64_t flags = cpu_save_flags_and_disable();

            ep->last = enqueue(&ep->ring, ep->buffer_physical, ep->length, TRB_NORMAL << 10 | TRB_IOC | TRB_ISP);
            doorbell(hc, slot, index);
            cpu_restore_flags(flags);
        }
    }
}

static bool listen(usb_device *d, uint8_t address, uint16_t length, usb_report_callback callback, void *context_)
{
    xhci_controller *hc    = of(d);
    slot_state      *s     = hc->slots[d->address];
    uint32_t         index = endpoint_index(address);

    // A bulk endpoint's buffer takes a transfer of up to 64 KiB, such as a USB network adapter's batch of frames. An
    // endpoint already listened to keeps its listener.
    if(!s || index < 2 || !(address & 0x80) || !s->endpoints[index].used || s->endpoints[index].callback || !length ||
       length > s->endpoints[index].buffer_size)
        return false;

    endpoint *ep    = &s->endpoints[index];
    uint64_t  flags = cpu_save_flags_and_disable();

    ep->length   = length;
    ep->context  = context_;
    ep->callback = callback;
    ep->last     = enqueue(&ep->ring, ep->buffer_physical, length, TRB_NORMAL << 10 | TRB_IOC | TRB_ISP);
    doorbell(hc, d->address, index);
    cpu_restore_flags(flags);
    return true;
}

/**
 * Stops listening to an endpoint: it is stopped (or reset, when its last report failed and halted it) and its ring
 * moved past the report's TRB, so that it is free for transfers again.
 */
static void unlisten(usb_device *d, uint8_t address)
{
    xhci_controller *hc    = of(d);
    slot_state      *s     = d->gone ? NULL : hc->slots[d->address];
    uint32_t         index = endpoint_index(address);

    if(!s || index < 2 || !s->endpoints[index].used || !s->endpoints[index].callback) return;

    endpoint *ep    = &s->endpoints[index];
    uint64_t  flags = cpu_save_flags_and_disable();

    ep->callback    = NULL;
    ep->failed_code = 0;
    ep->restarts    = 0;
    cpu_restore_flags(flags);

    uint32_t target = index << 16 | (uint32_t)d->address << 24;

    if(command(hc, 0, TRB_STOP_EP << 10 | target) != CC_SUCCESS) command(hc, 0, TRB_RESET_EP << 10 | target);

    command(hc, (ep->ring.physical + ep->ring.enqueue * sizeof(trb)) | ep->ring.cycle, TRB_SET_DEQUEUE << 10 | target);
}

// ----- Ports

/** Resets a port and says whether a device is there, enabled; its speed goes to @p speed. */
static bool reset_port(xhci_controller *hc, uint32_t port, uint8_t *speed)
{
    if(!(port_read(hc, port) & PORT_PP))
    {
        port_write(hc, port, PORT_PP, 0);
        timer_sleep(20);
    }

    if(!(port_read(hc, port) & PORT_CCS)) return false;

    if(hc->port_major[port] == 3)
    {
        // USB 3 ports enable themselves once their link trains; a warm reset helps those that do not.
        uint64_t until = timer_ticks() + 200;

        while(!(port_read(hc, port) & PORT_PED) && timer_ticks() < until) timer_sleep(5);

        if(!(port_read(hc, port) & PORT_PED))
        {
            port_write(hc, port, PORT_WPR, 0);
            wait_register(hc->op, OP_PORTSC + 0x10 * (port - 1), PORT_WRC, PORT_WRC, 500);
        }
    }
    else
    {
        port_write(hc, port, PORT_PR, 0);
        wait_register(hc->op, OP_PORTSC + 0x10 * (port - 1), PORT_PRC, PORT_PRC, 500);
    }

    timer_sleep(10);
    port_write(hc, port, 0, PORT_CHANGES);

    uint32_t status = port_read(hc, port);

    *speed = (uint8_t)(status >> 10 & 15);
    return (status & (PORT_CCS | PORT_PED)) == (PORT_CCS | PORT_PED);
}

/** Resets a root port and enumerates its device, counting the failures. */
static void enumerate_root(xhci_controller *hc, uint32_t port)
{
    uint8_t speed;
    char    name[24];

    if(reset_port(hc, port, &speed)) hc->roots[port] = usb_enumerate(&hc->host, NULL, (uint8_t)port, speed);

    base_snprintf(name, sizeof(name), "%s:%u", hc->host.name, port);
    usb_port_tried(&hc->retries[port], hc->roots[port] != NULL, name);
}

static void root_port_changed(xhci_controller *hc, uint32_t port)
{
    uint32_t status = port_read(hc, port);

    port_write(hc, port, 0, status & PORT_CHANGES);

    // A USB 3 port whose link failed is left Inactive, or in Compliance Mode, by the controller: it shows no device,
    // or one that is not enabled, and stays so until a warm reset, with the device still plugged in. The device
    // DOS64 knew there is gone; the reset brings the port back, and what is on it is enumerated anew, so that a disk
    // whose link failed once gets its letter back instead of staying lost until a restart.
    uint32_t link = status >> 5 & 15;

    if(hc->port_major[port] == 3 && (link == LINK_INACTIVE || link == LINK_COMPLIANCE))
    {
        klog("xhci", "%s:%u: the link failed (state %u), warm reset", hc->host.name, port, link);

        if(hc->roots[port])
        {
            klog("usb", "%s disconnected", hc->roots[port]->name);
            usb_remove(hc->roots[port]);
            hc->roots[port] = NULL;
        }

        port_write(hc, port, PORT_WPR, 0);
        wait_register(hc->op, OP_PORTSC + 0x10 * (port - 1), PORT_WRC, PORT_WRC, 500);
        timer_sleep(10);
        status = port_read(hc, port);
        port_write(hc, port, 0, status & PORT_CHANGES);
    }

    if(!(status & PORT_CCS))
    {
        if(hc->roots[port])
        {
            klog("usb", "%s disconnected", hc->roots[port]->name);
            usb_remove(hc->roots[port]);
            hc->roots[port] = NULL;
        }

        return;
    }

    // A device that does not work is tried only now and then (usb_port_retry).
    if(hc->roots[port] || !usb_port_may_try(&hc->retries[port])) return;

    timer_sleep(100);  // The connection settles.

    enumerate_root(hc, port);
}

static void port_work(void *argument)
{
    xhci_controller *hc = argument;

    hc->port_work_queued = false;

    // Called inside itself (a reset waits, and waits run work): the outer call sees the new changes.
    if(hc->in_port_work) return;

    hc->in_port_work = true;

    for(bool again = true; again;)
    {
        again = false;

        for(uint32_t port = 1; port <= hc->max_ports; port++)
        {
            uint64_t flags   = cpu_save_flags_and_disable();
            bool     changed = hc->port_changes[port / 32] >> (port % 32) & 1;

            hc->port_changes[port / 32] &= ~(1U << (port % 32));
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

static void queue_port_work(xhci_controller *hc)
{
    if(hc->port_work_queued || !hc->ready) return;

    hc->port_work_queued = work_defer(port_work, hc);
}

// ----- Controllers

/** Takes the controller from the firmware (USB Legacy Support), and notes which ports are USB 2 and which USB 3. */
static void extended_capabilities(xhci_controller *hc)
{
    uint32_t offset = (read32(hc->cap, CAP_HCCPARAMS1) >> 16) * 4;

    while(offset)
    {
        uint32_t value = read32(hc->cap, offset), id = value & 0xFF;

        if(id == 1)
        {
            write32(hc->cap, offset, value | 1U << 24);

            if(!wait_register(hc->cap, offset, 1U << 16, 0, 1000))
                klog("xhci", "the firmware does not let go of the controller");

            // No more SMIs for USB.
            write32(hc->cap, offset + 4, (read32(hc->cap, offset + 4) & 0xE0000000U) | 0xE0000000U);
        }
        else if(id == 2)
        {
            uint32_t ports = read32(hc->cap, offset + 8), first = ports & 0xFF, count = ports >> 8 & 0xFF;

            for(uint32_t p = first; p < first + count && p < 256; p++) hc->port_major[p] = (uint8_t)(value >> 24);
        }

        uint32_t next = value >> 8 & 0xFF;

        offset = next ? offset + next * 4 : 0;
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
                                 .unlisten           = unlisten};

static bool start_controller(xhci_controller *hc)
{
    uint32_t params1 = read32(hc->cap, CAP_HCSPARAMS1), params2 = read32(hc->cap, CAP_HCSPARAMS2);
    uint32_t cparams = read32(hc->cap, CAP_HCCPARAMS1);

    hc->max_slots    = params1 & 0xFF;
    hc->max_ports    = params1 >> 24;
    hc->ac64         = cparams & 1;
    hc->context_size = cparams & 4 ? 64 : 32;
    hc->op           = hc->cap + (read32(hc->cap, CAP_LENGTH) & 0xFF);
    hc->rt           = hc->cap + (read32(hc->cap, CAP_RTSOFF) & ~0x1FU);
    hc->db           = hc->cap + (read32(hc->cap, CAP_DBOFF) & ~3U);

    extended_capabilities(hc);

    // Stop and reset.
    write32(hc->op, OP_USBCMD, read32(hc->op, OP_USBCMD) & ~CMD_RUN);

    if(!wait_register(hc->op, OP_USBSTS, STS_HALTED, STS_HALTED, 100)) return false;

    write32(hc->op, OP_USBCMD, CMD_RESET);

    if(!wait_register(hc->op, OP_USBCMD, CMD_RESET, 0, 1000) ||
       !wait_register(hc->op, OP_USBSTS, STS_NOT_READY, 0, 1000))
        return false;

    if(!(read32(hc->op, OP_PAGESIZE) & 1)) return false;  // 4 KiB pages.

    write32(hc->op, OP_CONFIG, hc->max_slots);

    // The device context pointers, with the scratchpad buffers the controller asks for in entry 0.
    uint64_t physical;

    hc->dcbaa = dma_alloc(hc, 1, PAGE_SIZE, &physical);

    if(!hc->dcbaa) return false;

    write64(hc->op, OP_DCBAAP, physical);

    uint32_t scratchpads = (params2 >> 21 & 0x1F) << 5 | (params2 >> 27 & 0x1F);

    if(scratchpads)
    {
        uint64_t  array_physical;
        uint64_t *array = dma_alloc(hc, 1, PAGE_SIZE, &array_physical);

        if(!array) return false;

        for(uint32_t i = 0; i < scratchpads && i < 512; i++)
            if(!dma_alloc(hc, 1, PAGE_SIZE, &array[i])) return false;

        hc->dcbaa[0] = array_physical;
    }

    if(!ring_init(hc, &hc->commands)) return false;

    write64(hc->op, OP_CRCR, hc->commands.physical | 1);

    // One event ring segment of a page.
    uint64_t  table_physical;
    uint64_t *table = dma_alloc(hc, 1, PAGE_SIZE, &table_physical);

    hc->events = dma_alloc(hc, 1, PAGE_SIZE, &hc->events_physical);

    if(!table || !hc->events) return false;

    table[0]          = hc->events_physical;
    table[1]          = RING_TRBS;
    hc->event_dequeue = 0;
    hc->event_cycle   = 1;
    write32(hc->rt, RT_ERSTSZ, 1);
    write64(hc->rt, RT_ERDP, hc->events_physical);
    write64(hc->rt, RT_ERSTBA, table_physical);
    write32(hc->rt, RT_IMOD, 160);  // 40 us between interrupts, as Linux sets it.

    // Interrupter 0 signals MSI-X entry 0 or MSI; QEMU's controller has only MSI-X.
    uint8_t vector = (uint8_t)(VECTOR_BASE + hc->index);

    idt_set_handler(vector, interrupt);
    hc->interrupts = pci_enable_msix(hc->pci, 0, vector) ? "MSI-X" : pci_enable_msi(hc->pci, vector) ? "MSI" : NULL;
    hc->msi        = hc->interrupts != NULL;

    write32(hc->rt, RT_IMAN, 3);
    write32(hc->op, OP_USBCMD, CMD_RUN | (hc->msi ? CMD_INTE : 0));

    return wait_register(hc->op, OP_USBSTS, STS_HALTED, 0, 100);
}

static void init_controller(const pci_device *pci)
{
    if(controller_count == MAX_CONTROLLERS) return;

    xhci_controller *hc = &controllers[controller_count];
    pci_bar          bar;

    if(!pci_read_bar(pci, 0, &bar) || bar.io) return;

    hc->pci       = pci;
    hc->index     = (uint8_t)controller_count;
    hc->host.ops  = &ops;
    hc->host.data = hc;
    base_snprintf(hc->host.name, sizeof(hc->host.name), "xhci%u", controller_count);
    pci_enable(pci);
    hc->cap = vmm_map_device(bar.address, bar.size, VMM_WRITE | VMM_UNCACHED);

    if(!hc->cap) return;

    controller_count++;

    if(!start_controller(hc))
    {
        klog("xhci", "controller %02x:%02x.%u does not start", pci->bus, pci->device, pci->function);
        hc->events = NULL;
        return;
    }

    uint32_t version = read32(hc->cap, CAP_LENGTH) >> 16;

    klog("xhci", "controller %02x:%02x.%u, xHCI %x.%02x, %u slots, %u ports, %s", pci->bus, pci->device, pci->function,
         version >> 8, version & 0xFF, hc->max_slots, hc->max_ports, hc->msi ? hc->interrupts : "polled");

    // Ports the reset left unpowered, then what is connected already.
    for(uint32_t port = 1; port <= hc->max_ports; port++)
        if(!(port_read(hc, port) & PORT_PP)) port_write(hc, port, PORT_PP, 0);

    timer_sleep(100);

    for(uint32_t port = 1; port <= hc->max_ports; port++)
        if(port_read(hc, port) & PORT_CCS) enumerate_root(hc, port);

    // The changes the scan made, and any since.
    hc->ready = true;
    queue_port_work(hc);
}

void xhci_init(void)
{
    const pci_device *pci;

    // Controllers without MSI are polled from the first command on.
    if(pci_find_class(0x0C, 0x03, 0x30, 0)) timer_on_tick(poll);

    for(uint32_t i = 0; (pci = pci_find_class(0x0C, 0x03, 0x30, i)); i++) init_controller(pci);
}

void xhci_shutdown(void)
{
    // Halted, as Linux leaves them before switching off or restarting: the firmware's own USB code, which can run in
    // SMM from \_PTS or the reset, may wait for a controller to stop.
    for(uint32_t i = 0; i < controller_count; i++)
    {
        xhci_controller *hc = &controllers[i];

        if(!hc->op) continue;

        hc->ready = false;
        write32(hc->op, OP_USBCMD, read32(hc->op, OP_USBCMD) & ~(uint32_t)(CMD_RUN | CMD_INTE));

        if(!wait_register(hc->op, OP_USBSTS, STS_HALTED, STS_HALTED, 32))
            klog("xhci", "%s: does not halt", hc->host.name);
    }
}