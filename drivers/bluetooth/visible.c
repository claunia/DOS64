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
 * @file visible.c
 * @brief DOS64 being found (D387): a controller made visible for a while, BR/EDR's inquiry scan with its name, class of
 * device and extended inquiry response, LE's connectable advertising, and everything back to what reconnection needs
 * when the time is over.
 *
 * DOS64_SYS_BLUETOOTH_VISIBLE sets the time; a timer of its own, running only while a controller is visible or has to
 * be put back, sends the commands from deferred work, the controller held: the name, the class of device and the
 * extended inquiry response once, LE's advertising parameters, data and scan response, then the advertising turned on,
 * and on again once a central that connected to it has gone, as the controller stops advertising when a connection is
 * made. listen.c asks bt_visible() for the inquiry scan it adds to its page scan, for the devices it answers and for
 * its LE background scan, which waits while DOS64 advertises; connection.c for the LE connections it takes as the
 * peripheral; security.c for the pairings devices start, which bt_visible_user() says a user answers.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>

#include "bluetooth.h"
#include "controller.h"
#include "core/log.h"
#include "core/syscall.h"
#include "dev/timer.h"
#include "devices.h"
#include "discover.h"
#include "hci.h"
#include "visible.h"

#define TICK_MS    500
#define USER_MS    2500  ///< A program that answers calls DOS64_SYS_BLUETOOTH_VISIBLE_TIME at least this often.
#define CALLED_MAX 4     ///< Devices that called, kept with their class of device.
#define LINKS_MAX  16
#define TRIES      3  ///< Times advertising is tried before the controller is taken to refuse it while it is so.

typedef struct
{
    uint32_t generation;   ///< The controller's, as this was set.
    uint64_t until;        ///< When it stops being visible; 0 when it is not.
    uint64_t polled;       ///< When a program last asked how long it stays visible.
    bool     interactive;  ///< A user answers the pairings devices start.
    bool     applied;      ///< The name, class of device, EIR and advertising set on the controller.
    bool     advertising;  ///< LE's advertising is on.
    uint8_t  refused;      ///< Times the controller refused to advertise, since it was last asked to.
    uint8_t  called[CALLED_MAX][6];
    uint32_t called_class[CALLED_MAX];
    int      next_called;
} visibility;

static visibility visible[CONTROLLERS];
static int        timer = -1;

static visibility *of(const controller *c)
{
    visibility *v = &visible[c - bt_controllers];

    // A controller plugged in where another was starts invisible.
    if(v->generation != c->generation) *v = (visibility){.generation = c->generation};

    return v;
}

bool bt_visible(const controller *c)
{
    const visibility *v = of(c);

    return c->used && !c->gone && c->state == DOS64_BLUETOOTH_ON && v->until && timer_ticks() < v->until;
}

bool bt_visible_user(const controller *c)
{
    const visibility *v = of(c);

    return bt_visible(c) && v->interactive && timer_ticks() < v->polled + USER_MS;
}

void bt_visible_called(const controller *c, const uint8_t address[6], uint32_t device_class)
{
    visibility *v = of(c);

    base_memcpy(v->called[v->next_called], address, 6);
    v->called_class[v->next_called] = device_class;
    v->next_called                  = (v->next_called + 1) % CALLED_MAX;
}

uint8_t bt_visible_kind(const controller *c, const uint8_t address[6])
{
    const visibility *v = of(c);

    for(int i = 0; i < CALLED_MAX; i++)
        if(!base_memcmp(v->called[i], address, 6)) return bt_kind(v->called_class[i], true, 0, false);

    return DOS64_BLUETOOTH_KIND_UNKNOWN;
}

void bt_visible_reset(controller *c)
{
    visibility *v = of(c);

    // The reset turned the inquiry scan and the advertising off.
    if(v->until) klog("bluetooth", "%s: no longer visible: the controller was reset", c->name);

    *v = (visibility){.generation = c->generation};
}

// ----- The commands, from the timer's deferred work

/** Takes the controller for commands, or false when something else holds it. */
static bool hold(controller *c)
{
    if(c->busy) return false;

    c->busy = true;
    return true;
}

static void release(controller *c, uint32_t generation)
{
    if(c->generation == generation) bt_release(c);
}

/** Whether the controller has an LE connection as the peripheral: a central connected to its advertising. */
static bool peripheral_link(controller *c)
{
    uint32_t ids[LINKS_MAX];
    int      n = bt_links(bt_controller_index(c), ids, LINKS_MAX);

    for(int i = 0; i < n; i++)
    {
        bt_link_info info;

        if(bt_link_info_get(ids[i], &info) && info.le && !info.central) return true;
    }

    return false;
}

static void advertise(controller *c, visibility *v, bool on)
{
    uint8_t enable = on ? 1 : 0;

    if(bt_command_ok(c, on ? "starting to advertise" : "stopping advertising", HCI_LE_SET_ADVERTISING_ENABLE, &enable,
                     1, NULL, 0))
    {
        v->advertising = on;
        v->refused     = 0;
    }
    else if(!on)
        v->advertising = false;  // Not advertising, or gone: nothing more to stop.
    else if(++v->refused == TRIES)
        klog("bluetooth", "%s: the controller does not advertise now: found over BR/EDR only", c->name);
}

/** Tells the controller what DOS64 is, over BR/EDR and LE, and starts advertising. */
static void apply(controller *c, visibility *v)
{
    const char *name = dos64k_host_name();
    uint8_t     p[1 + BT_LOCAL_NAME_SIZE];

    if(!name || !name[0]) name = "DOS64";

    if(c->bredr)
    {
        const uint8_t device_class[3] = {(uint8_t)BT_DISCOVER_CLASS, (uint8_t)(BT_DISCOVER_CLASS >> 8),
                                         (uint8_t)(BT_DISCOVER_CLASS >> 16)};

        bt_discover_local_name(name, p);
        bt_command_ok(c, "writing the local name", HCI_WRITE_LOCAL_NAME, p, BT_LOCAL_NAME_SIZE, NULL, 0);
        bt_command_ok(c, "writing the class of device", HCI_WRITE_CLASS_OF_DEVICE, device_class, 3, NULL, 0);

        if(HCI_FEATURE_EIR(c->features))
        {
            p[0] = 0;  // FEC_Required: not.
            bt_discover_eir(name, p + 1);
            bt_command_ok(c, "writing the extended inquiry response", HCI_WRITE_EXTENDED_INQUIRY_RESPONSE, p,
                          1 + BT_EIR_SIZE, NULL, 0);
        }
    }

    if(c->le)
    {
        uint8_t parameters[BT_ADVERTISING_PARAM];

        bt_discover_advertising_parameters(parameters);
        bt_command_ok(c, "setting the advertising", HCI_LE_SET_ADVERTISING_PARAMETERS, parameters, sizeof(parameters),
                      NULL, 0);
        p[0] = (uint8_t)bt_discover_advertising(name, c->bredr, p + 1);
        bt_command_ok(c, "setting the advertising data", HCI_LE_SET_ADVERTISING_DATA, p, 1 + BT_ADVERTISING_SIZE, NULL,
                      0);
        p[0] = (uint8_t)bt_discover_scan_response(name, p + 1);
        bt_command_ok(c, "setting the scan response", HCI_LE_SET_SCAN_RESPONSE_DATA, p, 1 + BT_ADVERTISING_SIZE, NULL,
                      0);
    }

    v->applied = true;
    klog("bluetooth", "%s: visible as \"%s\" for %u s (%s%s%s)", c->name, name,
         (unsigned)((v->until - timer_ticks() + 999) / 1000), c->bredr ? "BR/EDR" : "",
         c->bredr && c->le ? " and " : "", c->le ? "LE" : "");
}

static void controller_tick(controller *c, uint64_t now, bool *busy)
{
    visibility *v          = of(c);
    uint32_t    generation = c->generation;
    bool        want       = v->until && now < v->until && c->state == DOS64_BLUETOOTH_ON;

    if(!want && v->until)
    {
        klog("bluetooth", "%s: no longer visible", c->name);
        v->until = 0;
    }

    // A central that connected stopped the advertising (volume 6, part B, 4.4.2.3): on again once it has gone.
    bool connected = c->le && want && peripheral_link(c);

    if(connected)
    {
        v->advertising = false;
        v->refused     = 0;
    }

    bool advertise_now = c->le && !v->advertising && !connected && v->refused < TRIES;

    if(want && (!v->applied || advertise_now))
    {
        if(hold(c))
        {
            if(!v->applied) apply(c, v);

            if(advertise_now && c->generation == generation) advertise(c, v, true);

            release(c, generation);
        }
    }
    else if(!want && (v->advertising || v->applied) && c->state == DOS64_BLUETOOTH_ON)
    {
        if(hold(c))
        {
            if(v->advertising) advertise(c, v, false);

            v->applied = false;
            release(c, generation);
        }
    }
    else if(!want)
        v->applied = v->advertising = false;

    if(v->until || v->advertising || v->applied) *busy = true;
}

static void tick(void *unused)
{
    bool     busy = false;
    uint64_t now  = timer_ticks();

    (void)unused;

    for(int index = 0;; index++)
    {
        controller *c = bt_controller_at((uint64_t)index);

        if(!c) break;

        if(!c->gone) controller_tick(c, now, &busy);
    }

    // Nothing visible and nothing to put back: the timer stops.
    if(!busy && timer >= 0)
    {
        dos64k_timer_remove(timer);
        timer = -1;
    }
}

// ----- System calls

static int64_t sys_visible(syscall_frame *frame)
{
    controller *c       = bt_controller_at(SYSCALL_ARG0(frame));
    uint64_t    seconds = SYSCALL_ARG1(frame);

    if(!c) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
    if(c->state != DOS64_BLUETOOTH_ON) return SYSCALL_ERROR(DOS64_E_NOT_READY);

    visibility *v   = of(c);
    uint64_t    now = timer_ticks();

    if(seconds > DOS64_BLUETOOTH_VISIBLE_SECONDS_MAX) seconds = DOS64_BLUETOOTH_VISIBLE_SECONDS_MAX;

    if(!seconds && v->until) klog("bluetooth", "%s: no longer visible", c->name);

    // 0 ends it now; the timer's next tick puts the controller back.
    v->until       = seconds ? now + seconds * 1000 : 0;
    v->interactive = (SYSCALL_ARG2(frame) & DOS64_BLUETOOTH_PAIR_INTERACTIVE) != 0;
    v->polled      = now;
    v->refused     = 0;

    if(seconds && v->applied) klog("bluetooth", "%s: visible for %u s more", c->name, (unsigned)seconds);

    if(timer < 0) timer = dos64k_timer_add(TICK_MS, tick, NULL);

    if(timer < 0)
    {
        klog("bluetooth", "no timer for being visible (error %d)", -timer);
        timer    = -1;
        v->until = 0;
        return SYSCALL_ERROR(DOS64_E_NOT_READY);
    }

    return 0;
}

static int64_t sys_visible_time(syscall_frame *frame)
{
    controller *c = bt_controller_at(SYSCALL_ARG0(frame));

    if(!c) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    visibility *v   = of(c);
    uint64_t    now = timer_ticks();

    if(!bt_visible(c)) return 0;

    v->polled = now;
    return (int64_t)((v->until - now + 999) / 1000);
}

void bt_visible_init(void)
{
    syscall_register(DOS64_SYS_BLUETOOTH_VISIBLE, sys_visible);
    syscall_register(DOS64_SYS_BLUETOOTH_VISIBLE_TIME, sys_visible_time);
}