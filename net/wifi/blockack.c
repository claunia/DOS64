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
 * @file blockack.c
 * @brief The 802.11 layer's Block Ack sessions (D309): the access point's sessions accepted, so that it sends
 * A-MPDUs, the station's own asked for, so that its device does, and the device told of both.
 *
 * Without a session each frame takes a turn at the air and is acknowledged by itself. In a session of one TID
 * (IEEE 802.11-2020 10.25), set up by an ADDBA request and response (9.6.4), the sender puts up to a window of frames
 * in one A-MPDU and the receiver answers them all with one Block Ack, which the device sends itself; the frames not
 * acknowledged are sent again later, out of order, and the receiver puts them back (reorder.c).
 *
 * Receiving: a device with WIFI_DEVICE_AMPDU_RX takes the access point's sessions of immediate Block Ack, for TIDs 0
 * to 7. A request is not answered as it comes: the device is told at the next tick (wifi_ba_service()), and what it
 * says is the answer, with a window of at most WIFI_BA_WINDOW frames. From then on the TID's frames go through the
 * window, unless the device reorders them itself (WIFI_DEVICE_REORDER). A Block Ack Request moves the window; a frame
 * missing is given up after WIFI_BA_HOLE_MS; a session without a frame for its timeout is ended with a DELBA.
 *
 * Sending: for a device with WIFI_DEVICE_AMPDU_TX, once WIFI_BA_AFTER data frames of a TID went on the connection,
 * the station asks for a session of it, of WIFI_BA_WINDOW frames, WIFI_BA_TRIES times at most. When the access point
 * agrees the device is told, and sends A-MPDUs from then on; when it refuses, the TID stays without a session for the
 * connection. A session the access point ends is asked for again after WIFI_BA_AGAIN.
 *
 * The sessions' frames are robust management frames: protected once management frames are. Every session ends with the
 * connection, which the device learns from set_peer. Nothing here waits for a device but wifi_ba_service(), which the
 * kernel's side, wifi.c, calls at its tick; the host's unit tests call it with a device of their own.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <net/wifi.h>

#define SHOWN     8  ///< Sessions and frames out of order logged before they are only counted.
#define MGMT_ROOM (WIFI_CCMP_HEADER + WIFI_CCMP_MIC)  ///< What protecting a management frame adds.

static void say(wifi_sta *s, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void say(wifi_sta *s, const char *format, ...)
{
    char    line[240];
    va_list arguments;

    if(!s->ops.log) return;

    va_start(arguments, format);
    base_vsnprintf(line, sizeof(line), format, arguments);
    va_end(arguments);
    s->ops.log(s->ops.context, line);
}

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/** Whether the station is associated: sessions are set up from then on. */
static bool associated(const wifi_sta *s)
{ return s->state >= DOS64_WIFI_STATE_HANDSHAKE && s->state <= DOS64_WIFI_STATE_CONNECTED; }

/** Whether the device reorders the frames of a session itself. */
static bool device_reorders(const wifi_sta *s) { return (s->device_flags & WIFI_DEVICE_REORDER) != 0; }

/** Whether the access point's sessions are taken: an HT connection, a device that receives A-MPDUs, and a window. */
static bool takes_sessions(const wifi_sta *s)
{ return s->ht && s->qos && (s->device_flags & WIFI_DEVICE_AMPDU_RX) && (device_reorders(s) || s->reorder_pool); }

/** A frame a window releases: the station's to take, in its order. */
static void released(void *context, uint8_t *frame, size_t length)
{
    wifi_sta *s = context;

    wifi_sta_data_accepted(s, frame, length, s->ba_now);
}

/** Empties a session's window, its frames released in order, or dropped without @p deliver. */
static void empty(wifi_sta *s, wifi_ba_rx *rx, bool deliver)
{
    if(s->reorder_pool && rx->state == WIFI_BA_ACTIVE)
        wifi_reorder_flush(&rx->reorder, s->reorder_pool, deliver ? released : NULL, s);
}

static void send_delba(wifi_sta *s, unsigned tid, bool initiator, uint16_t reason)
{
    uint8_t frame[32 + MGMT_ROOM];

    wifi_sta_send_robust(
        s, frame,
        wifi_delba(frame, sizeof(frame), s->mac, s->bssid, wifi_sta_next_sequence(s), tid, initiator, reason));
}

/** Answers the access point's request for the session of @p tid, and starts it when @p accepted. */
static void answer(wifi_sta *s, unsigned tid, bool accepted, int error)
{
    wifi_ba_rx *rx = &s->ba_rx[tid];
    uint8_t     frame[40 + MGMT_ROOM];

    wifi_sta_send_robust(s, frame,
                         wifi_addba_response(frame, sizeof(frame), s->mac, s->bssid, wifi_sta_next_sequence(s),
                                             rx->dialog, accepted ? 0 : WIFI_STATUS_DECLINED,
                                             wifi_ba_parameters(rx->amsdu, tid, rx->buffer), rx->timeout));

    if(!accepted)
    {
        rx->state = WIFI_BA_NONE;
        s->addba_declined++;
        say(s, "Block Ack session of TID %u: the device does not take it (error %d): declined (status %u)", tid, -error,
            WIFI_STATUS_DECLINED);
        return;
    }

    wifi_reorder_start(&rx->reorder, rx->start, rx->buffer);
    rx->state = WIFI_BA_ACTIVE;
    rx->last  = s->ba_now;

    if(++s->ba_rx_sessions <= SHOWN)
        say(s,
            "Block Ack session of TID %u accepted: A-MPDUs received, a window of %u frames from sequence number %u, "
            "%s, timeout %u TU, frames put in order by %s",
            tid, rx->buffer, rx->start, rx->amsdu ? "A-MSDUs in it" : "no A-MSDU in it", rx->timeout,
            device_reorders(s) ? "the device" : "the layer");
}

/** The access point asks to send A-MPDUs (9.6.4.2): dialog token, parameters, timeout, starting sequence control. */
static void request_received(wifi_sta *s, const uint8_t *b)
{
    uint16_t parameters = le16(b + 3), timeout = le16(b + 5), start = le16(b + 7);
    unsigned tid = (parameters >> 2) & 0x0F, buffer = parameters >> 6;
    bool     immediate = parameters & 0x02;

    if(!takes_sessions(s) || tid >= WIFI_BA_TIDS || !immediate)
    {
        uint8_t frame[40 + MGMT_ROOM];

        s->addba_declined++;
        wifi_sta_send_robust(s, frame,
                             wifi_addba_response(frame, sizeof(frame), s->mac, s->bssid, wifi_sta_next_sequence(s),
                                                 b[2], WIFI_STATUS_DECLINED, parameters, timeout));

        if(s->addba_declined <= SHOWN)
            say(s,
                "Block Ack session asked for, TID %u, %u frames, %s, starting at %u, timeout %u TU: declined (status "
                "%u), %s",
                tid, buffer, immediate ? "immediate" : "delayed", start >> 4, timeout, WIFI_STATUS_DECLINED,
                !takes_sessions(s)    ? "no A-MPDU"
                : tid >= WIFI_BA_TIDS ? "not a TID sessions are kept for"
                                      : "delayed Block Ack is not done");

        return;
    }

    wifi_ba_rx *rx = &s->ba_rx[tid];

    // One asked for again replaces the one there was: what its window holds is released first.
    empty(s, rx, true);

    rx->dialog  = b[2];
    rx->amsdu   = parameters & 0x01;
    rx->buffer  = (uint16_t)(buffer == 0 || buffer > WIFI_BA_WINDOW ? WIFI_BA_WINDOW : buffer);
    rx->timeout = timeout;
    rx->start   = start >> 4;
    rx->state   = WIFI_BA_ASKED;
}

/** The access point's answer to the station's request (9.6.4.3): dialog token, status, parameters, timeout. */
static void response_received(wifi_sta *s, const uint8_t *b, uint64_t now)
{
    uint16_t status = le16(b + 3), parameters = le16(b + 5);
    unsigned tid = (parameters >> 2) & 0x0F, buffer = parameters >> 6;

    if(tid >= WIFI_BA_TIDS) return;

    wifi_ba_tx *tx = &s->ba_tx[tid];

    if(tx->state != WIFI_BA_ASKED || tx->dialog != b[2]) return;

    if(status != 0 || !(parameters & 0x02))
    {
        tx->state = WIFI_BA_REFUSED;
        say(s, "Block Ack session of TID %u to send A-MPDUs in: refused by the access point, status %u%s", tid, status,
            status ? "" : ", delayed Block Ack");

        // An answer of success the station does not take leaves a session at the access point.
        if(status == 0) send_delba(s, tid, true, WIFI_REASON_BA_END);

        return;
    }

    tx->buffer   = (uint16_t)(buffer == 0 || buffer > WIFI_BA_WINDOW ? WIFI_BA_WINDOW : buffer);
    tx->amsdu    = parameters & 0x01;
    tx->timeout  = le16(b + 7);
    tx->state    = WIFI_BA_AGREED;
    tx->deadline = now;
}

/** A session ended by the access point (9.6.4.4): the DELBA Parameter Set, its initiator bit and TID, a reason. */
static void delba_received(wifi_sta *s, const uint8_t *b, uint64_t now)
{
    uint16_t parameters = le16(b + 2), reason = le16(b + 4);
    unsigned tid       = parameters >> 12;
    bool     initiator = parameters & 0x0800;

    if(tid >= WIFI_BA_TIDS)
    {
        say(s, "Block Ack session of TID %u ended by the access point, reason %u", tid, reason);
        return;
    }

    // The access point's own, which it sends in: what the window holds is released.
    if(initiator)
    {
        wifi_ba_rx *rx = &s->ba_rx[tid];

        if(rx->state == WIFI_BA_NONE) return;

        empty(s, rx, true);
        rx->state = rx->state == WIFI_BA_ACTIVE ? WIFI_BA_ENDING : WIFI_BA_NONE;
        say(s, "Block Ack session of TID %u, A-MPDUs received, ended by the access point, reason %u", tid, reason);
        return;
    }

    wifi_ba_tx *tx = &s->ba_tx[tid];

    if(tx->state == WIFI_BA_NONE || tx->state == WIFI_BA_REFUSED) return;

    // The device was told of an active one alone. Asked for again later.
    tx->state    = tx->state == WIFI_BA_ACTIVE ? WIFI_BA_ENDING : WIFI_BA_NONE;
    tx->deadline = now + WIFI_BA_AGAIN;
    say(s, "Block Ack session of TID %u, A-MPDUs sent, ended by the access point, reason %u", tid, reason);
}

void wifi_sta_reorder_pool(wifi_sta *sta, wifi_reorder_pool *pool) { sta->reorder_pool = pool; }

void wifi_ba_action(wifi_sta *sta, const uint8_t *body, size_t length, uint64_t now)
{
    if(!associated(sta) || length < 2) return;

    sta->ba_now = now;

    if(body[1] == WIFI_ADDBA_REQUEST && length >= 9)
        request_received(sta, body);
    else if(body[1] == WIFI_ADDBA_RESPONSE && length >= 9)
        response_received(sta, body, now);
    else if(body[1] == WIFI_DELBA && length >= 6)
        delba_received(sta, body, now);
}

void wifi_ba_control(wifi_sta *sta, const uint8_t *frame, size_t length, uint64_t now)
{
    unsigned tid;
    uint16_t start;

    // For the station.
    if(!associated(sta) || !wifi_parse_bar(frame, length, &tid, &start) || base_memcmp(frame + 4, sta->mac, 6)) return;

    // Of a session whose window the layer keeps: one that comes before the session is on, as an access point sends
    // it with its request, has no window to move.
    if(tid >= WIFI_BA_TIDS || sta->ba_rx[tid].state != WIFI_BA_ACTIVE || device_reorders(sta) || !sta->reorder_pool)
    {
        if(++sta->ba_bars_unused <= SHOWN)
            say(sta, "Block Ack Request of TID %u, from sequence number %u: no window of the layer's to move", tid,
                start);

        return;
    }

    wifi_ba_rx *rx     = &sta->ba_rx[tid];
    uint16_t    before = rx->reorder.start;

    sta->ba_now = now;
    rx->last    = now;

    unsigned given_up = wifi_reorder_move(&rx->reorder, sta->reorder_pool, start, now, released, sta);

    sta->ba_given_up += given_up;

    if(++sta->ba_bars <= SHOWN)
        say(sta, "Block Ack Request of TID %u: the window moves from sequence number %u to %u, %u frames given up", tid,
            before, rx->reorder.start, given_up);
}

bool wifi_ba_data(wifi_sta *sta, unsigned tid, uint16_t sequence, uint8_t *frame, size_t length, uint64_t now)
{
    if(tid >= WIFI_BA_TIDS || sta->ba_rx[tid].state != WIFI_BA_ACTIVE) return false;

    wifi_ba_rx *rx = &sta->ba_rx[tid];

    rx->last = now;

    if(device_reorders(sta) || !sta->reorder_pool) return false;

    sta->ba_now = now;

    unsigned r = wifi_reorder_input(&rx->reorder, sta->reorder_pool, sequence, frame, length, now, released, sta);

    // No frame left to hold it in: the other sessions' windows are emptied, which share them.
    if(r == WIFI_REORDER_DROPPED && length <= WIFI_FRAME_MAX)
    {
        for(unsigned other = 0; other < WIFI_BA_TIDS; other++)
            if(other != tid) empty(sta, &sta->ba_rx[other], true);

        r = wifi_reorder_input(&rx->reorder, sta->reorder_pool, sequence, frame, length, now, released, sta);
    }

    switch(r)
    {
        case WIFI_REORDER_RELEASED:
            sta->ba_in_order++;
            break;
        case WIFI_REORDER_HELD:
            if(++sta->ba_held <= SHOWN)
                say(sta, "frame %u of TID %u came before %u: held, %u in the window", sequence, tid, rx->reorder.start,
                    rx->reorder.held);

            break;
        case WIFI_REORDER_DUPLICATE:
            sta->ba_duplicates++;
            break;
        case WIFI_REORDER_OLD:
            sta->ba_old++;
            break;
        default:
            sta->ba_dropped++;
            break;
    }

    return true;
}

void wifi_ba_sent(wifi_sta *sta, unsigned tid)
{
    if(tid < WIFI_BA_TIDS) sta->ba_tx[tid].frames++;
}

/** Asks the access point for the session of @p tid the station sends A-MPDUs in. */
static void request(wifi_sta *s, unsigned tid, uint64_t now)
{
    wifi_ba_tx *tx = &s->ba_tx[tid];
    uint8_t     frame[40 + MGMT_ROOM];

    // The first frame it will hold: the next one numbered. Only TID 0's are sent, with the station's one counter.
    tx->start    = s->qos_sequence;
    tx->state    = WIFI_BA_ASKED;
    tx->deadline = now + WIFI_BA_TRY_MS;
    tx->tries++;
    wifi_sta_send_robust(s, frame,
                         wifi_addba_request(frame, sizeof(frame), s->mac, s->bssid, wifi_sta_next_sequence(s),
                                            tx->dialog, wifi_ba_parameters(false, tid, WIFI_BA_WINDOW), 0, tx->start));
    say(s, "Block Ack session of TID %u asked for, to send A-MPDUs in: %u frames from sequence number %u (try %u)", tid,
        WIFI_BA_WINDOW, tx->start, tx->tries);
}

void wifi_ba_tick(wifi_sta *sta, uint64_t now)
{
    sta->ba_now = now;

    if(!associated(sta)) return;

    for(unsigned tid = 0; tid < WIFI_BA_TIDS; tid++)
    {
        wifi_ba_rx *rx = &sta->ba_rx[tid];
        wifi_ba_tx *tx = &sta->ba_tx[tid];

        if(rx->state == WIFI_BA_ACTIVE && sta->reorder_pool && !device_reorders(sta))
        {
            unsigned given_up =
                wifi_reorder_expire(&rx->reorder, sta->reorder_pool, now, WIFI_BA_HOLE_MS, released, sta);

            if(given_up && (sta->ba_given_up += given_up) <= SHOWN)
                say(sta, "TID %u: %u frames missing given up after %u ms, the window now from sequence number %u", tid,
                    given_up, WIFI_BA_HOLE_MS, rx->reorder.start);
        }

        // Idle for its timeout, in TUs of 1024 microseconds: ended, and the access point told.
        if(rx->state == WIFI_BA_ACTIVE && rx->timeout && (now - rx->last) * 1000 > (uint64_t)rx->timeout * 1024)
        {
            empty(sta, rx, true);
            rx->state = WIFI_BA_ENDING;
            send_delba(sta, tid, false, WIFI_REASON_BA_TIMEOUT);
            say(sta, "Block Ack session of TID %u, A-MPDUs received, ended: no frame for its timeout of %u TU", tid,
                rx->timeout);
        }

        if(!(sta->device_flags & WIFI_DEVICE_AMPDU_TX) || !sta->ht || !sta->qos || !wifi_sta_connected(sta)) continue;

        if(tx->state == WIFI_BA_NONE && tx->frames >= WIFI_BA_AFTER && now >= tx->deadline)
        {
            // A dialog token of its own, never 0.
            if(++sta->ba_dialog == 0) sta->ba_dialog = 1;

            tx->dialog = sta->ba_dialog;
            tx->tries  = 0;
            request(sta, tid, now);
        }
        else if(tx->state == WIFI_BA_ASKED && now >= tx->deadline)
        {
            if(tx->tries < WIFI_BA_TRIES)
                request(sta, tid, now);
            else
            {
                tx->state = WIFI_BA_REFUSED;
                say(sta, "Block Ack session of TID %u to send A-MPDUs in: no answer after %u requests", tid, tx->tries);
            }
        }
    }
}

void wifi_ba_reset(wifi_sta *sta)
{
    for(unsigned tid = 0; tid < WIFI_BA_TIDS; tid++) empty(sta, &sta->ba_rx[tid], false);

    base_memset(sta->ba_rx, 0, sizeof(sta->ba_rx));
    base_memset(sta->ba_tx, 0, sizeof(sta->ba_tx));
    base_memset(sta->last_sequence_valid, 0, sizeof(sta->last_sequence_valid));

    if(sta->reorder_pool) sta->reorder_pool->used = 0;
}

/** The device's block_ack, or NULL for none or a driver built before it. */
static int (*device_block_ack(const dos64_wifi_device *device))(void *, const dos64_wifi_block_ack *)
{
    return device->size >= offsetof(dos64_wifi_device, block_ack) + sizeof(device->block_ack) ? device->block_ack
                                                                                              : NULL;
}

bool wifi_ba_service(wifi_sta *sta, dos64_wifi_device *device, const volatile unsigned *generation)
{
    int (*block_ack)(void *, const dos64_wifi_block_ack *) = device_block_ack(device);
    unsigned expected                                      = *generation;

    for(unsigned tid = 0; tid < WIFI_BA_TIDS; tid++)
    {
        wifi_ba_rx          *rx = &sta->ba_rx[tid];
        wifi_ba_tx          *tx = &sta->ba_tx[tid];
        dos64_wifi_block_ack b  = {.size = sizeof(b), .tid = (uint8_t)tid};
        int                  r  = 0;

        if(rx->state == WIFI_BA_ASKED || rx->state == WIFI_BA_ENDING)
        {
            bool start = rx->state == WIFI_BA_ASKED;

            b.action  = start ? DOS64_WIFI_BA_RX_START : DOS64_WIFI_BA_RX_STOP;
            b.amsdu   = rx->amsdu;
            b.buffer  = rx->buffer;
            b.start   = rx->start;
            b.timeout = rx->timeout;

            if(block_ack) r = block_ack(device->context, &b);

            if(*generation != expected) return false;

            // The connection may have ended while the device was told.
            if(start && rx->state == WIFI_BA_ASKED)
                answer(sta, tid, r == 0, r);
            else if(!start && rx->state == WIFI_BA_ENDING)
                rx->state = WIFI_BA_NONE;
        }

        if(tx->state == WIFI_BA_AGREED || tx->state == WIFI_BA_ENDING)
        {
            bool start = tx->state == WIFI_BA_AGREED;

            b.action  = start ? DOS64_WIFI_BA_TX_START : DOS64_WIFI_BA_TX_STOP;
            b.amsdu   = tx->amsdu;
            b.buffer  = tx->buffer;
            b.start   = tx->start;
            b.timeout = tx->timeout;
            r         = block_ack ? block_ack(device->context, &b) : 0;

            if(*generation != expected) return false;

            if(!start && tx->state == WIFI_BA_ENDING)
                tx->state = WIFI_BA_NONE;
            else if(start && tx->state == WIFI_BA_AGREED && r == 0)
            {
                tx->state = WIFI_BA_ACTIVE;

                if(++sta->ba_tx_sessions <= SHOWN)
                    say(sta,
                        "Block Ack session of TID %u agreed by the access point: A-MPDUs sent by the device, of up to "
                        "%u frames, from sequence number %u, timeout %u TU",
                        tid, tx->buffer, tx->start, tx->timeout);
            }
            else if(start && tx->state == WIFI_BA_AGREED)
            {
                tx->state = WIFI_BA_REFUSED;
                send_delba(sta, tid, true, WIFI_REASON_BA_END);
                say(sta, "Block Ack session of TID %u: the device does not send A-MPDUs in it (error %d): ended", tid,
                    -r);
            }
        }
    }

    return true;
}