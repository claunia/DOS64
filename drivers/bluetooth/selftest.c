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
 * @file selftest.c
 * @brief A test build's Bluetooth self test (D370): built only when DOS64_BLUETOOTH_SELFTEST names a device.
 *
 * Three seconds after the first controller is on, it connects to the device the build names, "BR:", "LE:" or "LER:"
 * (LE, random address) followed by its address written most significant byte first, and logs each step in the kernel's
 * log. On BR/EDR: the L2CAP information requests, an echo, a channel to SDP (PSM 1), a ServiceSearchAttributeRequest
 * for every record of the public browse group, and its answer; then the channel is closed and the connection ended. On
 * LE: the connection's parameters, ATT's Exchange MTU on its fixed channel and its answer, then, five seconds later,
 * the connection ended. "SCO" names no device: it tries the controller's synchronous side alone (D383), its voice
 * setting written and read back, then the USB transport's isochronous interface for one CVSD link for three seconds
 * and for a transparent one for one, which logs the packets each stream moved. Kernel-internal only: no program
 * reaches it.
 */

#include <base/string.h>
#include <dos64/driver.h>

#include "bluetooth.h"
#include "controller.h"
#include "core/log.h"
#include "l2cap.h"

#ifndef DOS64_BLUETOOTH_SELFTEST
#error "selftest.c is built only with DOS64_BLUETOOTH_SELFTEST"
#endif

typedef enum
{
    ACTION_NONE,
    ACTION_CONNECT,
    ACTION_DISCONNECT,
    ACTION_DONE,
    ACTION_SCO_CVSD,
    ACTION_SCO_TRANSPARENT,
    ACTION_SCO_OFF,
} action;

static struct
{
    bool     started;
    bool     sco;  ///< "SCO": the controller's synchronous side, no device.
    uint8_t  type;
    uint8_t  address[6];
    uint32_t link;
    uint16_t cid;
    int      timer;
    action   next;
    int      countdown;  ///< Seconds to the next action.
} test = {.timer = -1};

static void later(action what, int seconds)
{
    test.next      = what;
    test.countdown = seconds;
}

static int hex(char c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                  : -1;
}

static bool parse(const char *text)
{
    if(!base_strcmp(text, "SCO"))
    {
        test.sco = true;
        return true;
    }

    if(!base_strncmp(text, "BR:", 3))
    {
        test.type = BT_ADDRESS_BREDR;
        text += 3;
    }
    else if(!base_strncmp(text, "LER:", 4))
    {
        test.type = BT_ADDRESS_LE_RANDOM;
        text += 4;
    }
    else if(!base_strncmp(text, "LE:", 3))
    {
        test.type = BT_ADDRESS_LE_PUBLIC;
        text += 3;
    }
    else
        return false;

    // Written most significant byte first; HCI's order is the other.
    for(int i = 5; i >= 0; i--)
    {
        int high = hex(text[0]), low = high >= 0 ? hex(text[1]) : -1;

        if(low < 0 || (i && text[2] != ':')) return false;

        test.address[i] = (uint8_t)(high << 4 | low);
        text += i ? 3 : 2;
    }

    return *text == '\0';
}

static void log_bytes(const char *what, const uint8_t *data, size_t length)
{
    char text[3 * 24 + 1];
    int  at = 0;

    for(size_t i = 0; i < length && i < 24; i++)
    {
        static const char digits[] = "0123456789ABCDEF";

        text[at++] = digits[data[i] >> 4];
        text[at++] = digits[data[i] & 15];
        text[at++] = ' ';
    }

    text[at] = '\0';
    klog("bluetooth", "self test: %s, %u bytes: %s%s", what, (unsigned)length, text, length > 24 ? "..." : "");
}

// ----- SDP's channel

static void sdp_opened(void *context, uint32_t link, uint16_t cid)
{
    // ServiceSearchAttributeRequest, transaction 1: the public browse group's records (UUID 1002h), up to 1008 bytes
    // of attributes, all of them (0000h to FFFFh), no continuation.
    static const uint8_t request[] = {0x06, 0x00, 0x01, 0x00, 0x0F, 0x35, 0x03, 0x19, 0x10, 0x02,
                                      0x03, 0xF0, 0x35, 0x05, 0x0A, 0x00, 0x00, 0xFF, 0xFF, 0x00};

    (void)context;
    klog("bluetooth", "self test: SDP's channel open (CID %04x)", cid);

    int status = bt_l2cap_send(link, cid, request, sizeof(request));

    if(status) klog("bluetooth", "self test: the SDP request could not be sent (%d)", status);
}

static void sdp_received(void *context, uint32_t link, uint16_t cid, const uint8_t *data, size_t length)
{
    (void)context;
    log_bytes(length && data[0] == 0x07 ? "SDP's ServiceSearchAttributeResponse" : "SDP's answer", data, length);
    bt_l2cap_close(link, cid);
}

static void sdp_closed(void *context, uint32_t link, uint16_t cid, int reason)
{
    (void)context;
    (void)link;
    klog("bluetooth", "self test: SDP's channel %04x closed (%d)", cid, reason);
    later(ACTION_DISCONNECT, 2);
}

static const bt_channel_ops sdp_ops = {.opened = sdp_opened, .closed = sdp_closed, .received = sdp_received};

// ----- ATT's fixed channel

static void att_opened(void *context, uint32_t link, uint16_t cid)
{
    // Exchange MTU Request: 247.
    static const uint8_t request[] = {0x02, 0xF7, 0x00};

    (void)context;

    if(link != test.link) return;

    int status = bt_l2cap_send(link, cid, request, sizeof(request));

    klog("bluetooth", "self test: ATT's Exchange MTU Request sent (%d)", status);
}

static void att_received(void *context, uint32_t link, uint16_t cid, const uint8_t *data, size_t length)
{
    (void)context;
    (void)cid;

    if(link != test.link) return;

    if(length >= 3 && data[0] == 0x03)
        klog("bluetooth", "self test: ATT's Exchange MTU Response: the device takes %u bytes", data[1] | data[2] << 8);
    else
        log_bytes("ATT's PDU", data, length);
}

static void att_closed(void *context, uint32_t link, uint16_t cid, int reason)
{
    (void)context;
    (void)link;
    (void)cid;
    (void)reason;
}

static const bt_channel_ops att_ops = {.opened = att_opened, .closed = att_closed, .received = att_received};

// ----- The connection

static void echo(void *context, uint32_t link, int status, const uint8_t *data, size_t length)
{
    (void)context;

    if(status)
        klog("bluetooth", "self test: the echo was rejected");
    else
        log_bytes("echo answered", data, length);

    int result = bt_l2cap_open(link, L2CAP_PSM_SDP, &sdp_ops, NULL, &test.cid);

    klog("bluetooth", "self test: opening a channel to SDP: %d (CID %04x)", result, result ? 0 : test.cid);

    if(result) later(ACTION_DISCONNECT, 1);
}

static void connected(void *context, uint32_t link, int status)
{
    (void)context;

    if(status)
    {
        klog("bluetooth", "self test: the connection failed: %d", status);
        later(ACTION_DONE, 1);
        return;
    }

    bt_link_info info;

    if(bt_link_info_get(link, &info))
        klog("bluetooth", "self test: connected, link %u, handle %03x, %s, %s", link, info.handle,
             info.le ? "LE" : "BR/EDR", info.central ? "central" : "peripheral");

    if(test.type == BT_ADDRESS_BREDR)
    {
        static const uint8_t data[] = {'D', 'O', 'S', '6', '4'};

        klog("bluetooth", "self test: echo sent: %d", bt_link_echo(link, data, sizeof(data)));
    }
    else
        later(ACTION_DISCONNECT, 5);
}

static void disconnected(void *context, uint32_t link, uint8_t reason)
{
    (void)context;
    klog("bluetooth", "self test: link %u disconnected, reason %02x", link, reason);
    later(ACTION_DONE, 1);
}

static const bt_link_ops link_ops = {.connected = connected, .disconnected = disconnected, .echo = echo};

/** The first controller's voice setting written and read back, and its isochronous interface in a setting or off. */
static void sco_step(action what)
{
    controller *c = bt_controller_at(0);

    if(!c || !c->transport.sco)
    {
        klog("bluetooth", "self test: no controller with synchronous data");
        return;
    }

    if(what == ACTION_SCO_CVSD && !c->busy)
    {
        const uint8_t setting[2] = {(uint8_t)HCI_VOICE_CVSD, (uint8_t)(HCI_VOICE_CVSD >> 8)};
        uint8_t       read[2]    = {0};

        c->busy       = true;
        int written   = bt_command(c, HCI_WRITE_VOICE_SETTING, setting, 2, NULL, 0, 2000);
        int read_back = bt_command(c, HCI_READ_VOICE_SETTING, NULL, 0, read, 2, 2000);

        bt_release(c);
        klog("bluetooth", "self test: Write Voice Setting %04x: %d; Read Voice Setting: %d, %04x; SCO buffers %u of %u",
             HCI_VOICE_CVSD, written, read_back, read[0] | read[1] << 8, c->sco_packets, c->sco_mtu);
    }

    int size = c->transport.sco(c->transport.context, what == ACTION_SCO_OFF ? 0 : 1, what == ACTION_SCO_TRANSPARENT);

    klog("bluetooth", "self test: isochronous interface for %s: %d",
         what == ACTION_SCO_OFF    ? "no link"
         : what == ACTION_SCO_CVSD ? "a CVSD link"
                                   : "a transparent link",
         size);
}

static void tick(void *context)
{
    (void)context;

    if(test.next == ACTION_NONE || --test.countdown > 0) return;

    action what = test.next;

    test.next = ACTION_NONE;

    switch(what)
    {
        case ACTION_CONNECT:
        {
            int status = bt_connect(0, test.address, test.type, &link_ops, NULL, &test.link);

            klog("bluetooth", "self test: connecting to %s: %d", DOS64_BLUETOOTH_SELFTEST, status);

            if(status) later(ACTION_DONE, 1);

            break;
        }
        case ACTION_DISCONNECT:
            klog("bluetooth", "self test: disconnecting: %d", bt_disconnect(test.link, HCI_ERROR_REMOTE_USER));
            break;
        case ACTION_SCO_CVSD:
            sco_step(what);
            later(ACTION_SCO_TRANSPARENT, 3);
            break;
        case ACTION_SCO_TRANSPARENT:
            sco_step(what);
            later(ACTION_SCO_OFF, 1);
            break;
        case ACTION_SCO_OFF:
            sco_step(what);
            later(ACTION_DONE, 1);
            break;
        case ACTION_DONE:
            klog("bluetooth", "self test: done");
            dos64k_timer_remove(test.timer);
            test.timer = -1;
            break;
        default:
            break;
    }
}

void bt_selftest_start(void)
{
    if(test.started) return;

    test.started = true;

    if(!parse(DOS64_BLUETOOTH_SELFTEST))
    {
        klog("bluetooth", "self test: \"%s\" is no device: BR:, LE: or LER: and an address", DOS64_BLUETOOTH_SELFTEST);
        return;
    }

    if(!test.sco && test.type != BT_ADDRESS_BREDR) bt_l2cap_fixed(L2CAP_CID_ATT, &att_ops, NULL);

    test.timer = dos64k_timer_add(1000, tick, NULL);

    if(test.timer < 0)
    {
        klog("bluetooth", "self test: no timer");
        return;
    }

    klog("bluetooth", "self test: %s in 3 s",
         test.sco ? "the controller's synchronous side" : DOS64_BLUETOOTH_SELFTEST);
    later(test.sco ? ACTION_SCO_CVSD : ACTION_CONNECT, 3);
}