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
 * @file bluetooth.c
 * @brief The kernel's Bluetooth layer: its controllers, started and turned on and off, their scans, and the Bluetooth
 * system calls (D358, D359).
 *
 * A transport adds a controller and hands the layer each packet it puts together, in its interrupt. Events are taken
 * as they come: a command's result wakes the command waiting for it, and inquiry results, advertising reports and
 * remote names go into the controller's table of devices, with interrupts off. Commands go one at a time, from system
 * calls and deferred work, each waiting for its Command Complete or Command Status; a controller's busy flag keeps
 * them from overlapping, and its generation tells a waiting command that its controller went away. ACL data and the
 * connections' events go to connection.c, whose commands wait in a queue until the controller is not busy.
 *
 * A scan is a timer's steps, every 100 ms while one runs: BR/EDR's inquiry, then LE's active scanning, then a remote
 * name request to each BR/EDR device that gave no name, one at a time.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>

#include "arch/cpu.h"
#include "bluetooth.h"
#include "controller.h"
#include "core/log.h"
#include "core/syscall.h"
#include "core/work.h"
#include "dev/timer.h"
#include "devices.h"
#include "hci.h"
#include "hidhost.h"
#include "mm/kheap.h"
#include "security.h"
#include "vendor.h"

#define TICK_MS       100
#define RESET_TIMEOUT 5000   ///< And for a reset's, which some controllers take long over.
#define NAME_TIMEOUT  12000  ///< For a Remote Name Request Complete: past the page timeout, 5.12 s by default.

controller      bt_controllers[CONTROLLERS];
static int      order[CONTROLLERS];  ///< Slots, in the order the controllers were plugged in.
static int      count;
static uint32_t next_id = 1;
static int      timer   = -1;

static bool start_timer(void);
static void start(void *argument);

/** The controller programs call @p index: NULL past the last. */
static controller *by_index(uint64_t index) { return index < (uint64_t)count ? &bt_controllers[order[index]] : NULL; }

controller *bt_controller_at(uint64_t index) { return by_index(index); }

int bt_controller_index(const controller *c)
{
    for(int i = 0; i < count; i++)
        if(&bt_controllers[order[i]] == c) return i;

    return -1;
}

/** The address as it is written, its most significant byte first. */
static void address_text(const uint8_t address[6], char out[18])
{
    base_snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X", address[5], address[4], address[3], address[2], address[1],
                  address[0]);
}

static const char *version_name(uint8_t version)
{
    static const char *const names[] = {"1.0b", "1.1", "1.2", "2.0", "2.1", "3.0", "4.0", "4.1",
                                        "4.2",  "5.0", "5.1", "5.2", "5.3", "5.4", "6.0"};

    return version < sizeof(names) / sizeof(names[0]) ? names[version] : "?";
}

/**
 * Sends a command and waits for its result: the status it returned, 0 when it worked; -1 when it could not be sent or
 * the controller went away, -2 when no result came. Up to @p reply_size bytes of the return parameters after the
 * status go to @p reply.
 */
int bt_command(controller *c, uint16_t opcode, const void *parameters, uint8_t length, void *reply, size_t reply_size,
               uint32_t timeout)
{
    uint8_t  packet[HCI_COMMAND_HEADER + 255];
    size_t   size       = hci_command(packet, opcode, parameters, length);
    uint32_t generation = c->generation;
    uint64_t flags      = cpu_save_flags_and_disable();

    c->answered = false;
    c->pending  = opcode;
    cpu_restore_flags(flags);

    if(c->gone || c->transport.send(c->transport.context, HCI_COMMAND_PACKET, packet, size) < 0)
    {
        c->pending = 0;
        return -1;
    }

    uint64_t until = timer_ticks() + timeout;

    while(!c->answered && !c->gone && c->generation == generation && timer_ticks() < until) kernel_wait();

    if(c->gone || c->generation != generation) return -1;

    c->pending = 0;

    if(!c->answered)
    {
        klog("bluetooth", "%s: command %04x had no answer", c->name, opcode);
        return -2;
    }

    if(reply) base_memcpy(reply, c->answer, c->answer_length < reply_size ? c->answer_length : reply_size);

    return c->answer_status;
}

/** As bt_command(), logging a failure as @p what's. */
bool bt_command_ok(controller *c, const char *what, uint16_t opcode, const void *parameters, uint8_t length,
                   void *reply, size_t reply_size)
{
    int status = bt_command(c, opcode, parameters, length, reply, reply_size,
                            opcode == HCI_RESET ? RESET_TIMEOUT : COMMAND_TIMEOUT);

    if(status > 0) klog("bluetooth", "%s: %s failed: error %02x", c->name, what, status);

    return status == 0;
}

/** Resets the controller, reads what it is and sets it up: true when it works. */
static bool start_controller(controller *c)
{
    uint8_t  r[BT_ANSWER_MAX];
    uint64_t flags = cpu_save_flags_and_disable();

    c->state       = DOS64_BLUETOOTH_STARTING;
    c->phase       = SCAN_IDLE;
    c->table.count = 0;
    cpu_restore_flags(flags);

    // A controller that needs its vendor's setup is left alone until it has had it (D377).
    if(!bt_vendor_ready(c)) return false;

    // The reset ends every connection.
    bt_connections_reset(c);

    if(!bt_command_ok(c, "reset", HCI_RESET, NULL, 0, NULL, 0) ||
       !bt_command_ok(c, "reading the version", HCI_READ_LOCAL_VERSION, NULL, 0, r, 8))
    {
        if(!c->gone) c->state = DOS64_BLUETOOTH_FAILED;

        return false;
    }

    c->hci_version    = r[0];
    c->hci_revision   = (uint16_t)(r[1] | r[2] << 8);
    c->lmp_version    = r[3];
    c->manufacturer   = (uint16_t)(r[4] | r[5] << 8);
    c->lmp_subversion = (uint16_t)(r[6] | r[7] << 8);

    if(!bt_command_ok(c, "reading the features", HCI_READ_LOCAL_FEATURES, NULL, 0, c->features, 8) ||
       !bt_command_ok(c, "reading the address", HCI_READ_BD_ADDR, NULL, 0, c->address, 6))
    {
        if(!c->gone) c->state = DOS64_BLUETOOTH_FAILED;

        return false;
    }

    c->bredr = !HCI_FEATURE_NO_BREDR(c->features);
    c->le    = HCI_FEATURE_LE(c->features);

    // What follows may fail on a controller that lacks it: the controller works without.
    uint64_t mask = hci_event_mask();
    uint8_t  p[8];

    for(int i = 0; i < 8; i++) p[i] = (uint8_t)(mask >> (8 * i));

    bt_command_ok(c, "setting the event mask", HCI_SET_EVENT_MASK, p, 8, NULL, 0);

    if(c->bredr)
    {
        // Extended inquiry responses carry names, and RSSI the signal.
        p[0] = HCI_FEATURE_EIR(c->features) ? 2 : HCI_FEATURE_RSSI_INQUIRY(c->features) ? 1 : 0;

        if(p[0]) bt_command_ok(c, "setting the inquiry mode", HCI_WRITE_INQUIRY_MODE, p, 1, NULL, 0);
    }

    if(c->le)
    {
        if(c->bredr)
        {
            p[0] = 1;  // LE supported by the host...
            p[1] = 0;  // ...not simultaneously with BR/EDR on one link.
            bt_command_ok(c, "turning LE on", HCI_WRITE_LE_HOST_SUPPORT, p, 2, NULL, 0);
        }

        // Every LE event of 4.0: connections, advertising reports, connection updates, remote features, LTK requests;
        // and of 4.1 and 4.2, where the controller has them, the peripheral's connection parameter requests and the
        // enhanced connection complete.
        base_memset(p, 0, 8);
        p[0] = 0x3F;
        p[1] = 0x02;

        if(bt_command(c, HCI_LE_SET_EVENT_MASK, p, 8, NULL, 0, COMMAND_TIMEOUT) > 0)
        {
            p[0] = 0x1F;
            p[1] = 0;
            bt_command_ok(c, "setting the LE event mask", HCI_LE_SET_EVENT_MASK, p, 8, NULL, 0);
        }
    }

    bt_connections_start(c);
    bt_security_start(c);
    bt_listen_start(c);

    if(c->gone) return false;

    char address[18];

    address_text(c->address, address);
    klog("bluetooth", "%s: %s, Bluetooth %s (HCI revision %04x, LMP %s subversion %04x), manufacturer %u, %s%s%s",
         c->name, address, version_name(c->hci_version), c->hci_revision, version_name(c->lmp_version),
         c->lmp_subversion, c->manufacturer, c->bredr ? "BR/EDR" : "", c->bredr && c->le ? " and " : "",
         c->le ? "LE" : "");
    c->state = DOS64_BLUETOOTH_ON;

#ifdef DOS64_BLUETOOTH_SELFTEST
    bt_selftest_start();
#endif

    return true;
}

/** Waits for a step or a system call that sends commands to the controller to end, then marks it busy. */
static bool take(controller *c, uint32_t generation)
{
    while(c->busy && !c->gone && c->generation == generation) kernel_wait();

    if(c->gone || c->generation != generation) return false;

    c->busy = true;
    return true;
}

void bt_release(controller *c)
{
    c->busy = false;

    if(c->restart)
    {
        c->restart = false;

        if(!work_defer(start, c)) klog("bluetooth", "%s: not started again: deferred work is full", c->name);
    }
    else if(c->queued_head != c->queued_tail && !c->queued_queued)
    {
        c->queued_queued = true;

        if(!work_defer(bt_send_queued, c)) c->queued_queued = false;
    }
}

static void start(void *argument)
{
    controller *c          = argument;
    uint32_t    generation = c->generation;

    if(!c->used || c->gone) return;

    // Not waiting for the controller: what holds it may wait beneath this work, which bt_release() runs again.
    if(c->busy)
    {
        c->restart = true;
        return;
    }

    c->busy = true;
    start_controller(c);

    if(c->generation == generation) bt_release(c);
}

void bt_controller_start(controller *c)
{
    if(!work_defer(start, c)) klog("bluetooth", "%s: not started: deferred work is full", c->name);
}

int bt_controller_add(const bt_transport *transport)
{
    uint64_t flags = cpu_save_flags_and_disable();
    int      slot  = -1;

    for(int i = 0; i < CONTROLLERS && slot < 0; i++)
        if(!bt_controllers[i].used) slot = i;

    if(slot < 0)
    {
        cpu_restore_flags(flags);
        klog("bluetooth", "%s: no room for another controller", transport->name);
        return -1;
    }

    controller *c = &bt_controllers[slot];
    uint32_t    g = c->generation + 1;

    base_memset(c, 0, sizeof(*c));
    c->used       = true;
    c->id         = next_id++;
    c->generation = g;
    c->transport  = *transport;
    c->state      = DOS64_BLUETOOTH_STARTING;
    base_snprintf(c->name, sizeof(c->name), "hci%d", slot);
    base_strlcpy(c->device, transport->name, sizeof(c->device));
    c->transport.name = c->device;
    order[count++]    = slot;
    cpu_restore_flags(flags);

    if(!work_defer(start, c)) klog("bluetooth", "%s: not started: deferred work is full", c->name);

    return slot;
}

void bt_controller_remove(int slot)
{
    if(slot < 0 || slot >= CONTROLLERS) return;

    controller *c     = &bt_controllers[slot];
    uint64_t    flags = cpu_save_flags_and_disable();

    c->gone = true;
    c->generation++;
    c->used = false;

    for(int i = 0; i < count; i++)
        if(order[i] == slot)
        {
            for(int k = i + 1; k < count; k++) order[k - 1] = order[k];

            count--;
            break;
        }

    cpu_restore_flags(flags);
    klog("bluetooth", "%s: gone", c->name);

    // Its connections' owners are told from deferred work.
    if(!work_defer(bt_connections_gone, NULL))
        klog("bluetooth", "%s: connections kept: deferred work is full", c->name);
}

static void hardware_error(void *argument)
{
    controller *c = argument;

    if(!c->used || c->gone) return;

    klog("bluetooth", "%s: hardware error: started again", c->name);
    work_defer(start, c);
}

static void add_heard(controller *c, const bt_heard *heard, int found)
{
    for(int i = 0; i < found; i++) bt_table_add(&c->table, &heard[i], timer_ticks());
}

void bt_receive(int slot, uint8_t type, const uint8_t *p, size_t length)
{
    if(slot < 0 || slot >= CONTROLLERS) return;

    controller *c = &bt_controllers[slot];

    if(!c->used || c->gone || length < HCI_EVENT_HEADER || bt_vendor_receive(slot, type, p, length)) return;

    uint64_t flags = cpu_save_flags_and_disable();

    // ACL data and the connections' events are connection.c's.
    if(bt_connections_receive(c, type, p, length) || type != HCI_EVENT_PACKET)
    {
        cpu_restore_flags(flags);
        return;
    }

    bt_heard       heard[4];
    uint16_t       opcode;
    uint8_t        status;
    const uint8_t *parameters;
    size_t         parameters_length;
    int            found;

    switch(p[0])
    {
        case HCI_EV_COMMAND_COMPLETE:
        case HCI_EV_COMMAND_STATUS:
            if(hci_command_result(p, length, &opcode, &status, &parameters, &parameters_length) && c->pending &&
               opcode == c->pending)
            {
                if(parameters_length > BT_ANSWER_MAX) parameters_length = BT_ANSWER_MAX;

                base_memcpy(c->answer, parameters, parameters_length);
                c->answer_length = (uint8_t)parameters_length;
                c->answer_status = status;
                c->answered      = true;
            }

            break;
        case HCI_EV_INQUIRY_COMPLETE:
            c->inquiry_complete = true;
            break;
        case HCI_EV_INQUIRY_RESULT:
        case HCI_EV_INQUIRY_RESULT_RSSI:
        case HCI_EV_EXTENDED_INQUIRY_RESULT:
            found = hci_inquiry_results(p, length, heard, 4);
            add_heard(c, heard, found);
            c->inquiry_results += (uint32_t)found;
            break;
        case HCI_EV_LE_META:
            found = hci_advertising_reports(p, length, heard, 4);
            add_heard(c, heard, found);
            c->reports += (uint32_t)found;
            break;
        case HCI_EV_REMOTE_NAME_COMPLETE:
        {
            uint8_t address[6];

            if(!hci_remote_name(p, length, &status, address, heard[0].name)) break;

            int index = bt_table_find(&c->table, address, false);

            if(!status && index >= 0)
            {
                bt_table_set_name(&c->table, index, heard[0].name);
                c->names++;
            }

            if(!base_memcmp(address, c->name_address, 6)) c->name_complete = true;

            // A connected device's name, which its bond may lack.
            if(!status && !c->name_queued)
            {
                base_memcpy(c->named_address, address, 6);
                base_memcpy(c->named, heard[0].name, sizeof(c->named));
                c->name_queued = work_defer(bt_listen_named, c);
            }

            break;
        }
        case HCI_EV_HARDWARE_ERROR:
            work_defer(hardware_error, c);
            break;
        default:
            break;
    }

    cpu_restore_flags(flags);
}

// ----- Scanning

static void finish_scan(controller *c)
{
    int bredr = 0, le = 0, named = 0;

    uint64_t flags = cpu_save_flags_and_disable();

    for(int i = 0; i < c->table.count; i++)
    {
        const bt_device *d = &c->table.devices[i];

        bredr += (d->flags & DOS64_BLUETOOTH_DEVICE_BREDR) != 0;
        le += (d->flags & DOS64_BLUETOOTH_DEVICE_LE) != 0;
        named += (d->flags & DOS64_BLUETOOTH_DEVICE_NAME) != 0;
    }

    int devices = c->table.count;

    cpu_restore_flags(flags);
    c->phase = SCAN_IDLE;
    klog("bluetooth",
         "%s: scan ended after %llu ms: %d devices (%d BR/EDR, %d LE), %d with names; %u inquiry results, %u "
         "advertising reports, %u names asked for",
         c->name, (unsigned long long)(timer_ticks() - c->started), devices, bredr, le, named, c->inquiry_results,
         c->reports, c->names);
}

/** Asks the next BR/EDR device without a name for it, or ends the scan when none is left. */
static void next_name(controller *c)
{
    for(;;)
    {
        uint8_t  p[10];
        bool     found = false;
        uint64_t flags = cpu_save_flags_and_disable();

        for(int i = 0; i < c->table.count && !found; i++)
        {
            bt_device *d = &c->table.devices[i];

            if(!(d->flags & DOS64_BLUETOOTH_DEVICE_BREDR) || (d->flags & DOS64_BLUETOOTH_DEVICE_FULL_NAME) ||
               d->name_asked)
                continue;

            d->name_asked = true;
            found         = true;
            base_memcpy(p, d->address, 6);
            p[6] = d->page_known ? d->page_scan_repetition_mode : 2;  // R2 when not known.
            p[7] = 0;

            // The clock offset's bit 15 tells it is valid.
            uint16_t offset = d->page_known ? (uint16_t)(d->clock_offset | 0x8000) : 0;

            p[8] = (uint8_t)offset;
            p[9] = (uint8_t)(offset >> 8);
        }

        cpu_restore_flags(flags);

        if(!found)
        {
            finish_scan(c);
            return;
        }

        base_memcpy(c->name_address, p, 6);
        c->name_complete = false;

        if(bt_command(c, HCI_REMOTE_NAME_REQUEST, p, sizeof(p), NULL, 0, COMMAND_TIMEOUT) == 0)
        {
            c->name_waiting = true;
            c->until        = timer_ticks() + NAME_TIMEOUT;
            return;
        }

        if(c->gone) return;
    }
}

static void start_names(controller *c)
{
    c->phase        = SCAN_NAMES;
    c->name_waiting = false;
    next_name(c);
}

static void start_le(controller *c)
{
    if(c->le)
    {
        // The background scan for paired devices gives way, and starts again after.
        bt_listen_pause(c);

        // Active scanning, so that scan responses bring the names: 30 ms of each 60 ms, from DOS64's public address.
        const uint8_t parameters[] = {0x01, 0x60, 0x00, 0x30, 0x00, 0x00, 0x00};
        const uint8_t enable[]     = {0x01, 0x00};

        if(bt_command_ok(c, "setting LE's scan", HCI_LE_SET_SCAN_PARAMETERS, parameters, sizeof(parameters), NULL, 0) &&
           bt_command_ok(c, "starting LE's scan", HCI_LE_SET_SCAN_ENABLE, enable, sizeof(enable), NULL, 0))
        {
            c->phase = SCAN_LE;
            c->until = timer_ticks() + c->seconds * 1000ULL;
            return;
        }
    }

    start_names(c);
}

static void step(controller *c)
{
    if(!c->used || c->gone || c->phase == SCAN_IDLE || c->busy) return;

    if(c->state != DOS64_BLUETOOTH_ON)
    {
        c->phase = SCAN_IDLE;
        return;
    }

    uint32_t generation = c->generation;
    uint64_t now        = timer_ticks();

    c->busy = true;

    switch(c->phase)
    {
        case SCAN_START:
        {
            c->started         = now;
            c->inquiry_results = c->reports = c->names = 0;

            uint64_t flags = cpu_save_flags_and_disable();

            for(int i = 0; i < c->table.count; i++)
                if(!(c->table.devices[i].flags & DOS64_BLUETOOTH_DEVICE_FULL_NAME))
                    c->table.devices[i].name_asked = false;

            cpu_restore_flags(flags);

            if(c->bredr)
            {
                uint32_t      length = (c->seconds * 1000 + HCI_INQUIRY_UNIT_MS - 1) / HCI_INQUIRY_UNIT_MS;
                const uint8_t p[]    = {(uint8_t)HCI_GIAC, (uint8_t)(HCI_GIAC >> 8), (uint8_t)(HCI_GIAC >> 16),
                                        (uint8_t)(length < 1      ? 1
                                                  : length > 0x30 ? 0x30
                                                                  : length),
                                        0};

                c->inquiry_complete = false;

                if(bt_command_ok(c, "starting the inquiry", HCI_INQUIRY, p, sizeof(p), NULL, 0))
                {
                    c->phase = SCAN_INQUIRY;
                    c->until = now + p[3] * (uint64_t)HCI_INQUIRY_UNIT_MS + 2000;
                    break;
                }
            }

            start_le(c);
            break;
        }
        case SCAN_INQUIRY:
            if(c->inquiry_complete)
                start_le(c);
            else if(now >= c->until)
            {
                bt_command_ok(c, "cancelling the inquiry", HCI_INQUIRY_CANCEL, NULL, 0, NULL, 0);
                start_le(c);
            }

            break;
        case SCAN_LE:
            if(now >= c->until)
            {
                const uint8_t disable[] = {0x00, 0x00};

                bt_command_ok(c, "stopping LE's scan", HCI_LE_SET_SCAN_ENABLE, disable, sizeof(disable), NULL, 0);
                start_names(c);
            }

            break;
        case SCAN_NAMES:
            if(c->name_waiting && !c->name_complete && now < c->until) break;

            if(c->name_waiting && !c->name_complete)
                bt_command(c, HCI_REMOTE_NAME_REQUEST_CANCEL, c->name_address, 6, NULL, 0, COMMAND_TIMEOUT);

            c->name_waiting = false;
            next_name(c);
            break;
        default:
            break;
    }

    if(c->generation == generation) bt_release(c);
}

static void tick(void *context)
{
    (void)context;

    bool scanning = false;

    for(int i = 0; i < CONTROLLERS; i++)
    {
        step(&bt_controllers[i]);
        scanning |= bt_controllers[i].used && bt_controllers[i].phase != SCAN_IDLE;
    }

    if(!scanning && timer >= 0)
    {
        dos64k_timer_remove(timer);
        timer = -1;
    }
}

static bool start_timer(void)
{
    if(timer >= 0) return true;

    timer = dos64k_timer_add(TICK_MS, tick, NULL);

    if(timer >= 0) return true;

    klog("bluetooth", "no timer (error %d)", -timer);
    timer = -1;
    return false;
}

// ----- System calls

static int64_t check_size(const void *structure, uint32_t needed)
{
    uint32_t size;
    int64_t  status = user_read(&size, structure, sizeof(size));

    if(status < 0) return status;

    return size < needed ? SYSCALL_ERROR(DOS64_E_INVALID_DATA) : 0;
}

static void written_address(uint8_t out[6], const uint8_t address[6])
{
    for(int i = 0; i < 6; i++) out[i] = address[5 - i];
}

static int64_t sys_controller(syscall_frame *frame)
{
    void   *to     = (void *)SYSCALL_ARG1(frame);
    int64_t status = check_size(to, sizeof(dos64_bluetooth_controller));

    if(status < 0) return status;

    dos64_bluetooth_controller out   = {.size = sizeof(out)};
    uint64_t                   flags = cpu_save_flags_and_disable();
    controller                *c     = by_index(SYSCALL_ARG0(frame));

    if(c)
    {
        out.id             = c->id;
        out.state          = c->state;
        out.flags          = (uint8_t)((c->bredr ? DOS64_BLUETOOTH_BREDR : 0) | (c->le ? DOS64_BLUETOOTH_LE : 0) |
                                       (c->phase != SCAN_IDLE ? DOS64_BLUETOOTH_SCANNING : 0));
        out.hci_version    = c->hci_version;
        out.lmp_version    = c->lmp_version;
        out.hci_revision   = c->hci_revision;
        out.lmp_subversion = c->lmp_subversion;
        out.manufacturer   = c->manufacturer;
        out.vendor         = c->transport.vendor;
        out.product        = c->transport.product;
        written_address(out.address, c->address);
        base_memcpy(out.features, c->features, sizeof(out.features));
        base_strlcpy(out.name, c->name, sizeof(out.name));
        base_strlcpy(out.device, c->device, sizeof(out.device));
    }

    cpu_restore_flags(flags);
    return c ? user_write(to, &out, sizeof(out)) : SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
}

static int64_t sys_power(syscall_frame *frame)
{
    uint64_t    flags = cpu_save_flags_and_disable();
    controller *c     = by_index(SYSCALL_ARG0(frame));
    uint32_t    generation;

    if(c) generation = c->generation;

    cpu_restore_flags(flags);

    if(!c) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
    if(!take(c, generation)) return SYSCALL_ERROR(DOS64_E_NOT_READY);

    bool on = SYSCALL_ARG1(frame) != 0, worked;

    if(on)
        worked = start_controller(c);
    else
    {
        // A scan stops with the reset, which ends the inquiry, LE's scanning, a name asked for and the connections.
        c->phase = SCAN_IDLE;
        bt_connections_reset(c);
        worked = bt_command_ok(c, "reset", HCI_RESET, NULL, 0, NULL, 0);
        bt_listen_start(c);

        if(!c->gone) c->state = worked ? DOS64_BLUETOOTH_OFF : DOS64_BLUETOOTH_FAILED;

        if(worked) klog("bluetooth", "%s: off", c->name);
    }

    if(c->generation == generation) bt_release(c);

    return worked ? 0 : SYSCALL_ERROR(DOS64_E_NOT_READY);
}

static int64_t sys_scan(syscall_frame *frame)
{
    controller *c = by_index(SYSCALL_ARG0(frame));

    if(!c) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
    if(c->state != DOS64_BLUETOOTH_ON) return SYSCALL_ERROR(DOS64_E_NOT_READY);
    if(c->phase != SCAN_IDLE) return 0;

    uint64_t seconds = SYSCALL_ARG1(frame);

    c->seconds = !seconds                                     ? DOS64_BLUETOOTH_SCAN_SECONDS
                 : seconds > DOS64_BLUETOOTH_SCAN_SECONDS_MAX ? DOS64_BLUETOOTH_SCAN_SECONDS_MAX
                                                              : (uint32_t)seconds;
    c->phase   = SCAN_START;

    if(!start_timer())
    {
        c->phase = SCAN_IDLE;
        return SYSCALL_ERROR(DOS64_E_NOT_READY);
    }

    return 0;
}

static int64_t sys_scanning(syscall_frame *frame)
{
    controller *c = by_index(SYSCALL_ARG0(frame));

    return c ? c->phase != SCAN_IDLE : SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
}

static int64_t sys_devices(syscall_frame *frame)
{
    dos64_bluetooth_device *to     = (dos64_bluetooth_device *)SYSCALL_ARG1(frame);
    uint64_t                wanted = SYSCALL_ARG2(frame);
    bt_table               *copy   = kmalloc(sizeof(*copy));
    dos64_bluetooth_device *paired = kmalloc(sizeof(*paired) * DOS64_BLUETOOTH_PAIRED_MAX);

    bt_security_load();

    if(!copy || !paired)
    {
        kfree(copy);
        kfree(paired);
        return SYSCALL_ERROR(DOS64_E_NO_MEMORY);
    }

    uint64_t    flags = cpu_save_flags_and_disable();
    controller *c     = by_index(SYSCALL_ARG0(frame));

    if(c) base_memcpy(copy, &c->table, sizeof(*copy));

    cpu_restore_flags(flags);

    if(!c)
    {
        kfree(copy);
        kfree(paired);
        return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
    }

    // The devices heard, the strongest first, then those paired that were not heard.
    int      sorted[BT_DEVICES];
    int      heard   = bt_table_order(copy, sorted);
    int      unheard = bt_security_unheard(c, copy, paired, DOS64_BLUETOOTH_PAIRED_MAX);
    uint64_t now     = timer_ticks();
    int64_t  r       = heard + unheard;

    for(int i = 0; i < unheard && (uint64_t)(heard + i) < wanted && r >= 0; i++)
    {
        int64_t w = user_write(&to[heard + i], &paired[i], sizeof(paired[i]));

        if(w < 0) r = w;
    }

    for(int i = 0; i < heard && (uint64_t)i < wanted && r >= 0; i++)
    {
        const bt_device       *d   = &copy->devices[sorted[i]];
        dos64_bluetooth_device out = {.kind         = d->kind,
                                      .signal       = d->rssi,
                                      .flags        = (uint16_t)(d->flags | bt_security_flags(c, d)),
                                      .appearance   = d->appearance,
                                      .device_class = d->device_class,
                                      .age          = (uint32_t)((now - d->heard) / 1000)};

        // A paired device that changes its address is told by its identity, as BLUETOOTH.INI keeps it.
        uint8_t identity[6];
        bool    random;

        if(bt_security_identity(c, d, identity, &random))
        {
            written_address(out.address, identity);
            out.flags =
                (uint16_t)((out.flags & ~DOS64_BLUETOOTH_DEVICE_RANDOM) | (random ? DOS64_BLUETOOTH_DEVICE_RANDOM : 0));
        }
        else
            written_address(out.address, d->address);

        base_strlcpy(out.name, d->name, sizeof(out.name));

        if(bt_security_battery(c, d->address, &out.battery)) out.flags |= DOS64_BLUETOOTH_DEVICE_BATTERY;

        int64_t w = user_write(&to[i], &out, sizeof(out));

        if(w < 0) r = w;
    }

    kfree(copy);
    kfree(paired);
    return r;
}

void bluetooth_syscalls_init(void)
{
    syscall_register(DOS64_SYS_BLUETOOTH_CONTROLLER, sys_controller);
    syscall_register(DOS64_SYS_BLUETOOTH_POWER, sys_power);
    syscall_register(DOS64_SYS_BLUETOOTH_SCAN, sys_scan);
    syscall_register(DOS64_SYS_BLUETOOTH_SCANNING, sys_scanning);
    syscall_register(DOS64_SYS_BLUETOOTH_DEVICES, sys_devices);
    bt_security_init();
    bt_hid_init();
    bt_listen_init();
    bt_sdp_server_init();
    bt_rfcomm_init();
}