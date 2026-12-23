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
 * @brief DOS64's SDP server: the channels devices open to PSM 1, answered from DOS64's own records (D376).
 *
 * Devices look at the host's records before they go on: a DualSense that calls DOS64 opens SDP's channel first and
 * hangs up when it is refused, and headphones may look for an A2DP source and an AVRCP controller before they take a
 * stream or absolute volume. The records are DOS64's as a source of audio and a controller of its volume, which
 * BTAUDIO.SYS is; sdp.c puts the answers together.
 */

#include <dos64/driver.h>

#include "bluetooth.h"
#include "controller.h"
#include "core/log.h"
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

/// One answer at a time: the callbacks run one at a time, from deferred work, and bt_l2cap_send() copies it.
static uint8_t answer[ANSWER_ROOM];

static void opened(void *context, uint32_t link, uint16_t cid) { (void)context, (void)link, (void)cid; }

static void closed(void *context, uint32_t link, uint16_t cid, int reason)
{ (void)context, (void)link, (void)cid, (void)reason; }

static void received(void *context, uint32_t link, uint16_t cid, const uint8_t *data, size_t length)
{
    (void)context;

    size_t n =
        sdp_server_answer(records, (int)(sizeof(records) / sizeof(records[0])), data, length, answer, sizeof(answer));

    if(n) bt_l2cap_send(link, cid, answer, n);
}

static const bt_channel_ops ops = {.opened = opened, .closed = closed, .received = received};

void bt_sdp_server_init(void)
{
    if(bt_l2cap_listen(SDP_PSM, false, &ops, NULL)) klog("bluetooth", "SDP's channel could not be taken");
}