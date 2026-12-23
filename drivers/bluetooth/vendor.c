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
 * @file vendor.c
 * @brief Bluetooth controllers' vendor setups (D377): what a loadable driver registers to load a controller's firmware
 * before the layer starts it, and the HCI access it has meanwhile.
 *
 * As a controller starts, one whose IDs a registered setup names is left alone while its setup runs, at the next safe
 * point of the kernel, where it may read its firmware's files; the layer starts it after. Without a setup, one that
 * vendorid.c lists is asked whether it already runs its firmware, as FreeBSD's ng_ubt_intel and ng_ubt_rtl ask (an
 * Intel controller's image type, a Realtek one's LMP subversion): one that does is started at once, as after a restart
 * that kept it powered, and one that does not is left alone until a driver registers its setup. While a setup runs,
 * every event the controller sends goes to a ring of its own, from which the setup's commands take their Command
 * Complete or Command Status and its waits their vendor's events; ACL data is dropped.
 */

#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>

#include "arch/cpu.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/timer.h"
#include "hci.h"
#include "vendor.h"
#include "vendorid.h"

#define SETUPS        8
#define RING          16    ///< Events kept while a setup runs.
#define PROBE_TIMEOUT 2000  ///< Milliseconds for the answer to the question whether it runs its firmware.

typedef enum
{
    V_UNKNOWN,  ///< Not asked yet.
    V_READY,    ///< Needs no setup, or had it.
    V_WAITING,  ///< Needs one, which no driver registered.
    V_QUEUED,   ///< Its setup is queued or runs.
    V_FAILED,   ///< Its setup failed: tried again as BLUETOOTH turns it on.
} vendor_state;

typedef struct
{
    bool     taken;
    uint16_t length;
    uint8_t  data[HCI_EVENT_MAX];
} vendor_event;

struct dos64_bluetooth_hci
{
    controller                  *c;
    uint32_t                     generation;  ///< The controller's, as this was set for it.
    vendor_state                 state;
    const dos64_bluetooth_setup *setup;
    volatile bool                active;  ///< The controller's events come here.
    bool                         bulk;    ///< Its bulk IN endpoint's packets are taken as events.
    volatile uint32_t            head, tail;
    vendor_event                 ring[RING];
};

static struct dos64_bluetooth_hci   hcis[CONTROLLERS];
static const dos64_bluetooth_setup *setups[SETUPS];
static int                          setup_count;

static bool alive(const struct dos64_bluetooth_hci *h)
{ return h->c && h->c->used && !h->c->gone && h->c->generation == h->generation; }

/**
 * The hci of @p c, made anew for a controller new in its slot; NULL while the setup of the one before, which went away
 * as it ran, still ends, after which it starts this one.
 */
static struct dos64_bluetooth_hci *hci_of(controller *c)
{
    struct dos64_bluetooth_hci *h = &hcis[c - bt_controllers];

    if(h->c != c || h->generation != c->generation)
    {
        if(h->active) return NULL;

        uint64_t flags = cpu_save_flags_and_disable();

        h->active     = false;
        h->c          = c;
        h->generation = c->generation;
        h->state      = V_UNKNOWN;
        h->setup      = NULL;
        h->bulk       = false;
        h->head = h->tail = 0;
        cpu_restore_flags(flags);
    }

    return h;
}

static bool names(const dos64_bluetooth_setup *s, uint16_t vendor, uint16_t product)
{
    for(uint32_t i = 0; i < s->id_count; i++)
        if(s->ids[i].vendor == vendor &&
           (s->ids[i].product == product || s->ids[i].product == DOS64_BLUETOOTH_ANY_PRODUCT))
            return true;

    return false;
}

static const dos64_bluetooth_setup *setup_for(const controller *c)
{
    for(int i = 0; i < setup_count; i++)
        if(names(setups[i], c->transport.vendor, c->transport.product)) return setups[i];

    return NULL;
}

/** Sends the controller's events to the ring, from now until end(). */
static void begin(struct dos64_bluetooth_hci *h)
{
    uint64_t flags = cpu_save_flags_and_disable();

    h->head = h->tail = 0;
    h->active         = true;
    cpu_restore_flags(flags);
}

static void end(struct dos64_bluetooth_hci *h)
{
    if(h->bulk && alive(h)) h->c->transport.bulk_events(h->c->transport.context, false);

    h->bulk   = false;
    h->active = false;
}

bool bt_vendor_receive(int slot, uint8_t type, const uint8_t *packet, size_t length)
{
    struct dos64_bluetooth_hci *h = &hcis[slot];

    if(!h->active) return false;

    if(type == HCI_EVENT_PACKET && length >= HCI_EVENT_HEADER && length <= HCI_EVENT_MAX)
    {
        // Full: the oldest makes room.
        if(h->head - h->tail == RING) h->tail++;

        vendor_event *e = &h->ring[h->head % RING];

        e->taken  = false;
        e->length = (uint16_t)length;
        base_memcpy(e->data, packet, length);
        h->head++;
    }

    return true;
}

/** Passes over the events taken at the ring's tail. With interrupts off. */
static void compact(struct dos64_bluetooth_hci *h)
{
    while(h->tail != h->head && h->ring[h->tail % RING].taken) h->tail++;
}

DOS64_KERNEL_API int dos64k_bluetooth_hci_command(dos64_bluetooth_hci *h, uint32_t flags, uint16_t opcode,
                                                  const void *parameters, uint8_t length, void *reply, size_t size,
                                                  uint32_t milliseconds)
{
    if(!h || !alive(h) || !h->active) return -DOS64_E_NOT_READY;

    controller *c = h->c;
    uint8_t     packet[HCI_COMMAND_HEADER + 255];
    size_t      bytes = hci_command(packet, opcode, parameters, length);
    uint8_t     type  = HCI_COMMAND_PACKET;

    if(flags & DOS64_BLUETOOTH_HCI_BULK)
    {
        if(!c->transport.bulk_events) return -DOS64_E_NOT_SUPPORTED;

        if(!h->bulk)
        {
            c->transport.bulk_events(c->transport.context, true);
            h->bulk = true;
        }

        type = BT_TRANSPORT_BULK_COMMAND;
    }

    if(c->transport.send(c->transport.context, type, packet, bytes) < 0) return -DOS64_E_NOT_READY;

    if(flags & DOS64_BLUETOOTH_HCI_NO_WAIT) return 0;

    uint64_t until = timer_ticks() + milliseconds;

    for(;;)
    {
        int      result = -1;
        uint64_t saved  = cpu_save_flags_and_disable();

        for(uint32_t i = h->tail; i != h->head && result < 0; i++)
        {
            vendor_event  *e = &h->ring[i % RING];
            uint16_t       code;
            uint8_t        status;
            const uint8_t *returned;
            size_t         returned_length;

            if(e->taken || !hci_command_result(e->data, e->length, &code, &status, &returned, &returned_length))
                continue;

            // Another command's result is an old one's, which nobody waits for any more.
            e->taken = true;

            if(code != opcode) continue;

            uint8_t *out = reply;

            if(size)
            {
                out[0] = status;
                base_memcpy(out + 1, returned, returned_length < size - 1 ? returned_length : size - 1);
            }

            result = (int)(1 + returned_length);
        }

        compact(h);
        cpu_restore_flags(saved);

        if(result >= 0) return result;
        if(!alive(h)) return -DOS64_E_NOT_READY;
        if(timer_ticks() >= until) return -DOS64_E_TIMED_OUT;

        kernel_wait();
    }
}

DOS64_KERNEL_API int dos64k_bluetooth_hci_event(dos64_bluetooth_hci *h, uint8_t code, void *parameters, size_t size,
                                                uint32_t milliseconds)
{
    if(!h || !alive(h) || !h->active) return -DOS64_E_NOT_READY;

    uint64_t until = timer_ticks() + milliseconds;

    for(;;)
    {
        int      result = -1;
        uint64_t saved  = cpu_save_flags_and_disable();

        for(uint32_t i = h->tail; i != h->head && result < 0; i++)
        {
            vendor_event *e = &h->ring[i % RING];

            if(e->taken) continue;

            e->taken = true;

            if(e->data[0] != code) continue;

            size_t have = e->length - HCI_EVENT_HEADER;

            if(have > e->data[1]) have = e->data[1];

            base_memcpy(parameters, e->data + HCI_EVENT_HEADER, have < size ? have : size);
            result = (int)have;
        }

        compact(h);
        cpu_restore_flags(saved);

        if(result >= 0) return result;
        if(!alive(h)) return -DOS64_E_NOT_READY;
        if(timer_ticks() >= until) return -DOS64_E_TIMED_OUT;

        kernel_wait();
    }
}

/** Asks a controller vendorid.c lists whether it runs its firmware already. */
static bool runs_firmware(struct dos64_bluetooth_hci *h, bt_vendor_kind kind)
{
    uint8_t reply[255];
    int     length;
    bool    runs = false;

    begin(h);

    if(kind == BT_VENDOR_INTEL)
    {
        uint8_t all = 0xFF;

        length = dos64k_bluetooth_hci_command(h, 0, BT_VENDOR_INTEL_READ_VERSION, &all, 1, reply, sizeof(reply),
                                              PROBE_TIMEOUT);
        runs   = length > 0 && bt_vendor_intel_operational(reply, (size_t)length) == 1;
    }
    else if(kind == BT_VENDOR_REALTEK)
    {
        length =
            dos64k_bluetooth_hci_command(h, 0, HCI_READ_LOCAL_VERSION, NULL, 0, reply, sizeof(reply), PROBE_TIMEOUT);
        runs = length > 0 && !bt_vendor_realtek_rom(reply, (size_t)length);
    }

    end(h);
    return runs;
}

/** Runs the controller's setup, the controller marked busy: true when the layer may start it. */
static bool run_setup(struct dos64_bluetooth_hci *h)
{
    controller              *c    = h->c;
    dos64_bluetooth_hci_info info = {.size    = sizeof(info),
                                     .name    = c->name,
                                     .device  = c->device,
                                     .vendor  = c->transport.vendor,
                                     .product = c->transport.product};

    klog("bluetooth", "%s: %s sets it up", c->name, h->setup->name);
    begin(h);

    int result = h->setup->setup(h->setup->context, h, &info);

    end(h);

    if(!alive(h)) return false;

    if(result == 0 || result == -DOS64_E_NOT_SUPPORTED)
    {
        if(result) klog("bluetooth", "%s: not one %s knows: started as it is", c->name, h->setup->name);

        h->state = V_READY;
        return true;
    }

    klog("bluetooth", "%s: %s's setup failed (error %d): left alone", c->name, h->setup->name, -result);
    h->state = V_FAILED;
    c->state = DOS64_BLUETOOTH_FAILED;
    return false;
}

/** Runs a setup queued, at a safe point or from DriverEntry, then starts the controller. */
static void setup_work(void *argument)
{
    struct dos64_bluetooth_hci *h = argument;
    controller                 *c = h->c;

    if(!alive(h) || h->state != V_QUEUED) return;

    while(c->busy && alive(h)) kernel_wait();

    if(!alive(h)) return;

    c->busy    = true;
    bool ready = run_setup(h);

    // Gone as its setup ran, as a controller reset to its bootloader goes: the one plugged in since in its slot waited.
    if(!alive(h))
    {
        if(c->used && !c->gone && c->generation != h->generation) bt_controller_start(c);

        return;
    }

    bt_release(c);

    if(ready) bt_controller_start(c);
}

bool bt_vendor_ready(controller *c)
{
    struct dos64_bluetooth_hci *h = hci_of(c);

    if(!h) return false;
    if(h->state == V_READY) return true;
    if(h->state == V_QUEUED) return false;

    const dos64_bluetooth_setup *setup = setup_for(c);
    bt_vendor_kind               kind  = bt_vendor_kind_of(c->transport.vendor, c->transport.product);

    if(!setup && kind == BT_VENDOR_NONE)
    {
        h->state = V_READY;
        return true;
    }

    // Without its setup, one kept powered through a restart, or set up before, is started as it is.
    if(!setup && h->state != V_WAITING && runs_firmware(h, kind))
    {
        h->state = V_READY;
        return true;
    }

    if(!alive(h)) return false;

    if(!setup)
    {
        if(h->state != V_WAITING)
            klog("bluetooth", "%s: needs its firmware: left alone until a driver loads it (%s)", c->name,
                 bt_vendor_driver(kind));

        h->state = V_WAITING;
        return false;
    }

    h->setup = setup;
    h->state = V_QUEUED;

    if(!work_defer_safe(setup_work, h))
    {
        klog("bluetooth", "%s: its setup was not queued: safe work is full", c->name);
        h->state = V_FAILED;
    }

    return false;
}

DOS64_KERNEL_API int dos64k_bluetooth_setup_register(const dos64_bluetooth_setup *setup)
{
    if(!setup || !setup->setup || !setup->ids || !setup->id_count) return -DOS64_E_INVALID_PARAMETER;
    if(setup_count == SETUPS) return -DOS64_E_NO_MEMORY;

    setups[setup_count++] = setup;
    klog("bluetooth", "%s's setup registered", setup->name ? setup->name : "a driver");

    // Its controllers are set up now, DriverEntry being where it may read files and wait: those that wait for it, and
    // those started without it as they ran their firmware already, which are started again after.
    for(int i = 0; i < CONTROLLERS; i++)
    {
        struct dos64_bluetooth_hci *h = &hcis[i];

        if(!alive(h) || !names(setup, h->c->transport.vendor, h->c->transport.product)) continue;
        if(h->state != V_WAITING && (h->state != V_READY || h->setup)) continue;

        h->setup = setup;
        h->state = V_QUEUED;
        setup_work(h);
    }

    return 0;
}