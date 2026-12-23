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
 * @file sdpserver.c
 * @brief DOS64's SDP server: the channels devices open to PSM 1, answered from DOS64's own records (D376, D383).
 *
 * Devices look at the host's records before they go on: a DualSense that calls DOS64 opens SDP's channel first and
 * hangs up when it is refused, and headphones may look for an A2DP source and an AVRCP controller before they take a
 * stream or absolute volume. The records are DOS64's as a source of audio and a controller of its volume, which
 * BTAUDIO.SYS is, and those the kernel's code and loadable drivers add with bt_sdp_add() for the services they offer
 * (a headset's audio gateway over RFCOMM, a serial port), each given its handle; sdp.c puts the answers together.
 */

#include <dos64/driver.h>

#include "arch/cpu.h"
#include "bluetooth.h"
#include "controller.h"
#include "core/log.h"
#include "mm/kheap.h"
#include "sdp.h"

/// The PSM of SDP's channel.
#define SDP_PSM 0x0001

/// The most bytes an answer has: what every BR/EDR channel takes, L2CAP's default MTU.
#define ANSWER_ROOM 672

/** An A2DP source (Audio Source, AVDTP 1.3 on PSM 0019h, A2DP 1.3), a player. */
static const uint8_t a2dp_source[] = {
    0x35, 0x40, 0x09, 0x00, 0x00, 0x0A, 0x00, 0x01, 0x00, 0x01, 0x09, 0x00, 0x01, 0x35, 0x03, 0x19, 0x11,
    0x0A, 0x09, 0x00, 0x04, 0x35, 0x10, 0x35, 0x06, 0x19, 0x01, 0x00, 0x09, 0x00, 0x19, 0x35, 0x06, 0x19,
    0x00, 0x19, 0x09, 0x01, 0x03, 0x09, 0x00, 0x05, 0x35, 0x03, 0x19, 0x10, 0x02, 0x09, 0x00, 0x09, 0x35,
    0x08, 0x35, 0x06, 0x19, 0x11, 0x0D, 0x09, 0x01, 0x03, 0x09, 0x03, 0x11, 0x09, 0x00, 0x01};

/** An AVRCP controller (AVCTP 1.4 on PSM 0017h, AVRCP 1.6), category 1, which sets a sink's absolute volume. */
static const uint8_t avrcp_controller[] = {
    0x35, 0x43, 0x09, 0x00, 0x00, 0x0A, 0x00, 0x01, 0x00, 0x02, 0x09, 0x00, 0x01, 0x35, 0x06, 0x19, 0x11, 0x0E,
    0x19, 0x11, 0x0F, 0x09, 0x00, 0x04, 0x35, 0x10, 0x35, 0x06, 0x19, 0x01, 0x00, 0x09, 0x00, 0x17, 0x35, 0x06,
    0x19, 0x00, 0x17, 0x09, 0x01, 0x04, 0x09, 0x00, 0x05, 0x35, 0x03, 0x19, 0x10, 0x02, 0x09, 0x00, 0x09, 0x35,
    0x08, 0x35, 0x06, 0x19, 0x11, 0x0E, 0x09, 0x01, 0x06, 0x09, 0x03, 0x11, 0x09, 0x00, 0x01};

static const sdp_record records[] = {
    {     a2dp_source,      sizeof(a2dp_source)},
    {avrcp_controller, sizeof(avrcp_controller)},
};

#define STATIC_RECORDS (int)(sizeof(records) / sizeof(records[0]))
#define ADDED_MAX      16          ///< Records added by the kernel's code and drivers.
#define ADDED_LENGTH   512         ///< The longest of them.
#define FIRST_HANDLE   0x00010010  ///< The handle of the first added, after those of the records above.

typedef struct
{
    uint32_t handle;  ///< 0 for a free entry.
    uint8_t *data;
    size_t   length;
} added_record;

static added_record added[ADDED_MAX];
static uint32_t     next_handle = FIRST_HANDLE;

/// One answer at a time: the callbacks run one at a time, from deferred work, and bt_l2cap_send() copies it.
static uint8_t answer[ANSWER_ROOM];

static void opened(void *context, uint32_t link, uint16_t cid) { (void)context, (void)link, (void)cid; }

static void closed(void *context, uint32_t link, uint16_t cid, int reason)
{ (void)context, (void)link, (void)cid, (void)reason; }

static void received(void *context, uint32_t link, uint16_t cid, const uint8_t *data, size_t length)
{
    (void)context;

    sdp_record all[STATIC_RECORDS + ADDED_MAX];
    int        count = 0;

    for(int i = 0; i < STATIC_RECORDS; i++) all[count++] = records[i];

    for(int i = 0; i < ADDED_MAX; i++)
        if(added[i].handle) all[count++] = (sdp_record){added[i].data, added[i].length};

    size_t n = sdp_server_answer(all, count, data, length, answer, sizeof(answer));

    if(n) bt_l2cap_send(link, cid, answer, n);
}

static const bt_channel_ops ops = {.opened = opened, .closed = closed, .received = received};

void bt_sdp_server_init(void)
{
    if(bt_l2cap_listen(SDP_PSM, false, &ops, NULL)) klog("bluetooth", "SDP's channel could not be taken");
}

int bt_sdp_add(const uint8_t *record, size_t length, uint32_t *handle)
{
    // A data element sequence whose first attribute is the record's handle, a 32-bit integer, which is written here.
    sdp_element e;
    size_t      header = length >= 2 && record[0] == 0x35 ? 2 : length >= 3 && record[0] == 0x36 ? 3 : 0;

    if(!record || !handle || length > ADDED_LENGTH || !header || !sdp_validate(record, length) ||
       !sdp_element_parse(record, length, &e) || e.size != length || length < header + 8 || record[header] != 0x09 ||
       record[header + 1] || record[header + 2] || record[header + 3] != 0x0A)
        return -DOS64_E_INVALID_DATA;

    uint8_t *copy = kmalloc(length);

    if(!copy) return -DOS64_E_NO_MEMORY;

    for(size_t i = 0; i < length; i++) copy[i] = record[i];

    uint64_t flags = cpu_save_flags_and_disable();

    for(int i = 0; i < ADDED_MAX; i++)
        if(!added[i].handle)
        {
            uint32_t h = next_handle++;

            copy[header + 4] = (uint8_t)(h >> 24);
            copy[header + 5] = (uint8_t)(h >> 16);
            copy[header + 6] = (uint8_t)(h >> 8);
            copy[header + 7] = (uint8_t)h;
            added[i]         = (added_record){h, copy, length};
            cpu_restore_flags(flags);
            *handle = h;
            return 0;
        }

    cpu_restore_flags(flags);
    kfree(copy);
    return -DOS64_E_NO_MEMORY;
}

int bt_sdp_remove(uint32_t handle)
{
    uint8_t *data  = NULL;
    uint64_t flags = cpu_save_flags_and_disable();

    for(int i = 0; i < ADDED_MAX && handle; i++)
        if(added[i].handle == handle)
        {
            data     = added[i].data;
            added[i] = (added_record){0};
        }

    cpu_restore_flags(flags);

    if(!data) return -DOS64_E_INVALID_HANDLE;

    kfree(data);
    return 0;
}