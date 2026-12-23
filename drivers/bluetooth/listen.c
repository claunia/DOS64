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
 * @file listen.c
 * @brief Paired devices coming back by themselves (D376): the controller listening for the BR/EDR ones that call,
 * scanning for the LE ones that advertise, and the names of devices paired with no scan before.
 *
 * Every half second, for each controller that is on: page scan is turned on while it has a BR/EDR bond, off when it
 * has none, and the devices that call are answered when they are paired (reconnect.c decides); LE's passive scan runs
 * while an LE device paired is not connected, no program scans and no connection is being made, and a paired device
 * heard advertising as connectable is connected to, its scan stopped meanwhile, the bond's LTK then encrypting the
 * link (security.c) and HID over GATT taking it (hidhost.c). A device that does not answer is tried again later. The
 * connections made or taken here that no profile uses after a while are let go. A paired device without a name is
 * asked for it as it connects.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>

#include "arch/cpu.h"
#include "bluetooth.h"
#include "controller.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/timer.h"
#include "devices.h"
#include "hci.h"
#include "hidhost.h"
#include "iso.h"
#include "reconnect.h"
#include "security.h"
#include "visible.h"

#define TICK_MS      500
#define RETRIES      8
#define OWNED        8
#define GRACE_MS     15000  ///< A connection of ours no profile uses after this long is let go.
#define FRESH_MS     1500   ///< An advertisement is acted on this long after it was heard.
#define BRIEF_MS     10000  ///< A connection that went sooner counts as an attempt that failed.
#define SECURE_MS    3000   ///< A device that called and did not encrypt by then is asked to authenticate.
#define SECURE_LINKS 16

/** A device's attempts, by its bond's address. */
typedef struct
{
    bool     used;
    uint8_t  controller[6];
    uint8_t  address[6];
    bt_retry retry;
} retry_entry;

/** A connection made or taken here: let go when no profile uses it. */
typedef struct
{
    uint32_t link;
    uint64_t since;
    bool     le;
    bool     asked;  ///< Authentication was asked for.
    uint8_t  controller[6];
    uint8_t  bond[6];  ///< The bond's address, for its attempts.
} owned_link;

static retry_entry retries[RETRIES];
static owned_link  owned[OWNED];
static int         timer = -1;

static void address_text(const uint8_t address[6], char out[18])
{
    base_snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X", address[5], address[4], address[3], address[2], address[1],
                  address[0]);
}

static retry_entry *retry_of(const uint8_t controller[6], const uint8_t address[6])
{
    retry_entry *free_one = NULL;

    for(int i = 0; i < RETRIES; i++)
    {
        if(retries[i].used && !base_memcmp(retries[i].controller, controller, 6) &&
           !base_memcmp(retries[i].address, address, 6))
            return &retries[i];

        if(!retries[i].used && !free_one) free_one = &retries[i];
    }

    // The oldest attempts make room: the first entry.
    if(!free_one) free_one = &retries[0];

    *free_one = (retry_entry){.used = true};
    base_memcpy(free_one->controller, controller, 6);
    base_memcpy(free_one->address, address, 6);
    return free_one;
}

static owned_link *owned_of(uint32_t link)
{
    for(int i = 0; i < OWNED; i++)
        if(owned[i].link == link) return &owned[i];

    return NULL;
}

static void own(uint32_t link, bool le, const uint8_t controller[6], const uint8_t bond[6])
{
    owned_link *o = owned_of(0);

    if(!o) return;

    *o = (owned_link){.link = link, .since = timer_ticks(), .le = le};
    base_memcpy(o->controller, controller, 6);
    base_memcpy(o->bond, bond, 6);
}

// ----- The connections' owner

static bool accept(void *context, int index, const uint8_t address[6], uint32_t device_class)
{
    controller *c = bt_controller_at((uint64_t)index);
    int         count;

    (void)context;

    if(!c) return false;

    const bt_bond *bonds = bt_security_bonds(&count, NULL);

    char text[18];

    address_text(address, text);

    if(!bt_reconnect_accept(bonds, count, c->address, address))
    {
        // While DOS64 is visible, devices that are not paired call to pair (visible.c).
        if(bt_visible(c))
        {
            klog("bluetooth", "%s: %s calls while DOS64 is visible: answered", c->name, text);
            bt_visible_called(c, address, device_class);
            return true;
        }

        klog("bluetooth", "%s: a device that is not paired called: refused", c->name);
        return false;
    }

    klog("bluetooth", "%s: %s calls: answered", c->name, text);

    // Its class of device tells what it is, which a device paired with no scan before did not say.
    bt_security_describe(c, address, NULL, bt_kind(device_class, true, 0, false));
    return true;
}

static void connected(void *context, uint32_t link, int status)
{
    bt_link_info info;

    (void)context;

    if(status || !bt_link_info_get(link, &info)) return;

    controller *c = bt_controller_at((uint64_t)info.controller);

    if(c) own(link, info.le, c->address, info.address);
}

static void disconnected(void *context, uint32_t link, uint8_t reason)
{
    owned_link *o = owned_of(link);

    (void)context;
    (void)reason;

    if(!o) return;

    // A connection that went at once, as when the device lost its keys, is an attempt that failed.
    if(o->le && timer_ticks() < o->since + BRIEF_MS)
        bt_retry_failed(&retry_of(o->controller, o->bond)->retry, timer_ticks());

    *o = (owned_link){0};
}

static void le_connected(void *context, uint32_t link, int status)
{
    retry_entry *r = context;

    if(status)
    {
        if(r) bt_retry_failed(&r->retry, timer_ticks());

        return;
    }

    bt_link_info info;

    if(!bt_link_info_get(link, &info)) return;

    if(r)
    {
        bt_retry_reset(&r->retry);
        own(link, true, r->controller, r->address);
    }
}

static const bt_link_ops incoming_ops = {.accept = accept, .connected = connected, .disconnected = disconnected};
static const bt_link_ops le_ops       = {.connected = le_connected, .disconnected = disconnected};

// ----- LE's background scan

static void stop_background(controller *c)
{
    const uint8_t disable[] = {0x00, 0x00};

    if(!c->background) return;

    bt_command_ok(c, "stopping LE's background scan", HCI_LE_SET_SCAN_ENABLE, disable, sizeof(disable), NULL, 0);
    c->background = false;
}

void bt_listen_pause(controller *c) { stop_background(c); }

static void start_background(controller *c)
{
    // Passive, 30 ms of each 60 ms, from DOS64's public address, every advertisement reported: a paired device's
    // heard again after an attempt that failed.
    const uint8_t parameters[] = {0x00, 0x60, 0x00, 0x30, 0x00, 0x00, 0x00};
    const uint8_t enable[]     = {0x01, 0x00};

    if(bt_command_ok(c, "setting LE's background scan", HCI_LE_SET_SCAN_PARAMETERS, parameters, sizeof(parameters),
                     NULL, 0) &&
       bt_command_ok(c, "starting LE's background scan", HCI_LE_SET_SCAN_ENABLE, enable, sizeof(enable), NULL, 0))
    {
        c->background       = true;
        c->background_since = timer_ticks();
        klog("bluetooth", "%s: scanning for paired LE devices", c->name);
    }
}

/** Takes the controller for commands from this deferred work, or false when something else holds it. */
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

/** A paired LE device heard advertising as connectable, and not connected: connected to. */
static void look(controller *c, int index, const bt_bond *bonds, int count, const bool *connected_bonds)
{
    uint64_t now = timer_ticks();

    for(int k = 0; k < BT_DEVICES; k++)
    {
        bt_device d;
        bool      have  = false;
        uint64_t  flags = cpu_save_flags_and_disable();

        if(k < c->table.count)
        {
            d    = c->table.devices[k];
            have = true;
        }

        cpu_restore_flags(flags);

        if(!have) break;

        if(!(d.flags & DOS64_BLUETOOTH_DEVICE_LE) || d.connectable < c->background_since ||
           now > d.connectable + FRESH_MS)
            continue;

        int b = bt_reconnect_advertiser(bonds, count, c->address, d.address, d.random);

        if(b < 0 || connected_bonds[b]) continue;

        retry_entry *r = retry_of(c->address, bonds[b].address);

        if(!bt_retry_allowed(&r->retry, now)) continue;

        char     text[18], bond[18];
        uint32_t link, generation = c->generation;

        address_text(d.address, text);
        address_text(bonds[b].address, bond);

        // The legacy LE Create Connection is not mixed with scanning.
        if(!hold(c)) return;

        stop_background(c);
        release(c, generation);

        int status =
            bt_connect(index, d.address, d.random ? BT_ADDRESS_LE_RANDOM : BT_ADDRESS_LE_PUBLIC, &le_ops, r, &link);

        klog("bluetooth", "%s: paired device %s advertises as %s: connecting (%d)", c->name, bond, text, status);

        if(status) bt_retry_failed(&r->retry, now);

        return;
    }
}

// ----- Every half second

static void let_go_unused(uint64_t now)
{
    for(int i = 0; i < OWNED; i++)
    {
        owned_link  *o = &owned[i];
        bt_link_info info;

        if(!o->link) continue;

        if(!bt_link_info_get(o->link, &info))
        {
            // Still being made, or gone without telling.
            if(now > o->since + GRACE_MS) *o = (owned_link){0};

            continue;
        }

        // A device that called asks for what it needs, as a keyboard asks for encryption; one that has not by now is
        // asked to authenticate with its link key, which encryption follows.
        controller *c = bt_controller_at((uint64_t)info.controller);

        if(!o->le && !o->asked && now >= o->since + SECURE_MS && c && !bt_security_encrypted(o->link) &&
           bt_security_bond(c, info.address, NULL))
        {
            uint8_t parameters[2] = {(uint8_t)info.handle, (uint8_t)(info.handle >> 8)};

            o->asked = true;
            klog("bluetooth", "link %u: not encrypted yet: authenticating", o->link);
            bt_queue_command(c, HCI_AUTHENTICATION_REQUESTED, parameters, 2, 0);
        }

        // Used by the HID host, or held by a loadable driver, as BTAUDIO.SYS holds headphones; nor while a device that
        // called to pair is paired, which waits for its user and DOS64's.
        if(now < o->since + GRACE_MS || bt_hid_holds(o->link) || bt_export_holds(o->link) ||
           bt_security_pairing_on(o->link))
            continue;

        klog("bluetooth", "link %u: no profile uses it: let go", o->link);
        bt_disconnect(o->link, HCI_ERROR_REMOTE_USER);
        o->since = now;
    }
}

static void controller_tick(controller *c, int index, uint64_t now)
{
    int            count;
    const bt_bond *bonds = bt_security_bonds(&count, NULL);

    (void)now;

    if(c->state != DOS64_BLUETOOTH_ON || c->gone) return;

    // BR/EDR: page scan while a device paired may call, and inquiry scan with it while DOS64 is visible.
    uint8_t scan = c->bredr ? bt_reconnect_scan_enable(bonds, count, c->address) : BT_SCAN_NONE;

    if(c->bredr && bt_visible(c)) scan = BT_SCAN_INQUIRY | BT_SCAN_PAGE;

    if(scan != c->scan_enable && bt_queue_command(c, HCI_WRITE_SCAN_ENABLE, &scan, 1, 0))
    {
        c->scan_enable = scan;
        klog("bluetooth", "%s: %s", c->name,
             scan & BT_SCAN_INQUIRY ? "discoverable"
             : scan                 ? "listening for paired devices"
                                    : "no longer listening for paired devices");
    }

    if(!c->le) return;

    // Which LE bonds are connected.
    bool     connected_bonds[BT_BONDS_MAX] = {0};
    uint32_t ids[SECURE_LINKS];
    int      n = bt_links(index, ids, SECURE_LINKS);

    for(int i = 0; i < n; i++)
    {
        bt_link_info info;

        if(!bt_link_info_get(ids[i], &info) || !info.le) continue;

        int b =
            bt_reconnect_advertiser(bonds, count, c->address, info.address, info.address_type == BT_ADDRESS_LE_RANDOM);

        if(b >= 0) connected_bonds[b] = true;
    }

    bool missing = false;

    for(int b = 0; b < count && !missing; b++)
        if(!base_memcmp(bonds[b].controller, c->address, 6) && (bonds[b].keys & BT_BOND_LTK) &&
           !(bonds[b].ltk_flags & BT_LTK_PERIPHERAL) && !connected_bonds[b])
            missing = true;

    // Not while DOS64 advertises, being visible: legacy scanning and advertising together are not every controller's.
    bool     may        = missing && c->phase == SCAN_IDLE && !c->connecting && !bt_visible(c);
    uint32_t generation = c->generation;

    if(may && !c->background && hold(c))
    {
        start_background(c);
        release(c, generation);
    }
    else if(!may && c->background && c->phase == SCAN_IDLE && hold(c))
    {
        stop_background(c);
        release(c, generation);
    }

    if(c->background && c->generation == generation) look(c, index, bonds, count, connected_bonds);
}

static void tick(void *unused)
{
    (void)unused;

    uint64_t now = timer_ticks();

    for(int index = 0;; index++)
    {
        controller *c = bt_controller_at((uint64_t)index);

        if(!c) break;

        controller_tick(c, index, now);
    }

    let_go_unused(now);
}

// ----- The rest

void bt_listen_start(controller *c)
{
    // The reset turned page scan and LE's scan off, and DOS64's visibility.
    c->scan_enable = BT_SCAN_NONE;
    c->background  = false;
    bt_visible_reset(c);

    if(timer >= 0) return;

    timer = dos64k_timer_add(TICK_MS, tick, NULL);

    if(timer < 0)
    {
        klog("bluetooth", "no timer for paired devices (error %d)", -timer);
        timer = -1;
    }
}

void bt_listen_link_up(uint32_t link)
{
    bt_link_info info;
    bt_bond      bond;

    if(!bt_link_info_get(link, &info) || info.le) return;

    controller *c = bt_controller_at((uint64_t)info.controller);

    if(!c || !bt_security_bond(c, info.address, &bond) || bond.name[0]) return;

    bt_listen_ask_name(c, info.address);
}

void bt_listen_ask_name(controller *c, const uint8_t address[6])
{
    // Remote Name Request: the address, page scan repetition mode R2, a reserved byte, no clock offset.
    uint8_t p[10] = {0};

    base_memcpy(p, address, 6);
    p[6] = 2;
    bt_queue_command(c, HCI_REMOTE_NAME_REQUEST, p, sizeof(p), 0);
}

void bt_listen_named(void *argument)
{
    controller *c = argument;
    uint8_t     address[6];
    char        name[BT_NAME_MAX + 1];
    uint64_t    flags = cpu_save_flags_and_disable();

    base_memcpy(address, c->named_address, 6);
    base_memcpy(name, c->named, sizeof(name));
    c->name_queued = false;
    cpu_restore_flags(flags);

    if(c->used && !c->gone) bt_security_describe(c, address, name, DOS64_BLUETOOTH_KIND_UNKNOWN);
}

void bt_listen_init(void)
{
    bt_link_listen(&incoming_ops, NULL);
    bt_visible_init();
}