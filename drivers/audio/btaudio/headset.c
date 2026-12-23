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
 * @file headset.c
 * @brief BTAUDIO.SYS's headsets: a headset's voice as a device of the mixer of its own, through the Headset profile
 * (D383).
 *
 * As the user decided for M28, a headset is a device of the mixer for each profile it has, chosen with MIXER and never
 * switched by itself: its A2DP device (btaudio.c) plays in stereo, and its "(headset)" device plays and records in
 * mono. A paired audio device whose SDP records have a headset's (HSP 1.2's 1131h, or 1108h) gets its "(headset)"
 * device as it first connects, and DOS64, the audio gateway, opens an RFCOMM DLC to the headset's channel, or takes the
 * one the headset opens to DOS64's (its record is in DOS64's SDP records). While the "(headset)" device is chosen in
 * MIXER to play or to record, or plays or records, the headset's A2DP stream is held suspended and a synchronous link
 * set up, CVSD from 16-bit samples; once neither, the link is ended and A2DP let go. The device runs at 16 kHz, the
 * Hands-Free profile's wide band rate, so that one device serves both profiles; a CVSD link's 8 kHz is halved and
 * doubled by hfprate.c. The link's packets are filled from the mixer and given to it in the controller's
 * isochronous interrupt, at the controller's pace. MIXER's master volume is the headset's speaker gain (+VGS), its
 * microphone volume the headset's (+VGM), and the headset's own changes come back to MIXER; its button is a key, Space,
 * whether it sends AT+CKPD or, as many do, AVRCP's PLAY or PAUSE.
 */

#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <string.h>

#include "headset.h"
#include "hfprate.h"
#include "hsp.h"
#include "sdp.h"

#define HEADSETS    4
#define TICK_MS     200
#define RETRY_MS    5000  ///< Between tries of a DLC or a synchronous link that failed.
#define SDP_BUFFER  1024
#define SAMPLES_MAX 128     ///< Of a SCO packet at 8 kHz: its 255 bytes at most.
#define BUTTON_KEY  0x3920  ///< Space: its scan code and its character.
#define VOICE_RATE  16000

typedef struct
{
    bool               used;
    bool               registered;
    bool               looked;  ///< Its SDP records were read.
    bool               has_hsp;
    int                controller;
    uint8_t            address[6];
    char               name[DOS64_BLUETOOTH_NAME_MAX + 12];
    dos64_audio_device device;

    uint32_t  link;
    uint16_t  sdp_cid;
    sdp_query query;
    uint8_t   records[SDP_BUFFER];
    uint8_t   channel;  ///< The headset's RFCOMM server channel.

    uint32_t dlc;
    bool     dlc_open;
    uint64_t dlc_after;
    hsp_ag   ag;

    uint32_t      sco;
    bool          sco_opening;
    volatile bool sco_up;
    uint64_t      sco_after;
    int           sco_failures;
    bool          held;  ///< Its A2DP stream is held suspended.

    volatile bool     playing, recording;
    volatile unsigned volume, mic;  ///< 0 to 100.
    volatile bool     gains_queued;

    hfp_rate     down, up;
    hfp_voice_in in;
    int16_t      out_frames[4 * SAMPLES_MAX];
    int16_t      out_mono[2 * SAMPLES_MAX];
    int16_t      in_mono[SAMPLES_MAX];
    int16_t      in_wide[2 * SAMPLES_MAX];
    int16_t      in_frames[4 * SAMPLES_MAX];
} headset;

static headset                       headsets[HEADSETS];
static dos64_bluetooth_client       *bt;
static dos64_bluetooth_rfcomm_client rfcomm;
static dos64_bluetooth_sco_client    voice;
static uint8_t                       server_channel;
static uint32_t                      record_handle;

// ----- Finding

static headset *by_link(uint32_t link)
{
    for(int i = 0; i < HEADSETS; i++)
        if(link && headsets[i].used && headsets[i].link == link) return &headsets[i];

    return NULL;
}

static headset *by_address(int controller, const uint8_t address[6])
{
    for(int i = 0; i < HEADSETS; i++)
        if(headsets[i].used && headsets[i].controller == controller && !memcmp(headsets[i].address, address, 6))
            return &headsets[i];

    return NULL;
}

static headset *by_dlc(uint32_t dlc)
{
    for(int i = 0; i < HEADSETS; i++)
        if(dlc && headsets[i].used && headsets[i].dlc == dlc) return &headsets[i];

    return NULL;
}

static headset *by_sco(uint32_t sco)
{
    for(int i = 0; i < HEADSETS; i++)
        if(sco && headsets[i].used && headsets[i].sco == sco) return &headsets[i];

    return NULL;
}

// ----- The mixer's device, whose calls may come with interrupts off

static void apply_gains(void *context)
{
    headset *h = context;

    h->gains_queued = false;

    if(!h->dlc_open) return;

    hsp_gain(&h->ag, false, hsp_gain_of_percent(h->volume));
    hsp_gain(&h->ag, true, hsp_gain_of_percent(h->mic));
}

static bool start_playing(dos64_audio_device *device)
{
    ((headset *)device->context)->playing = true;
    return true;
}

static void stop_playing(dos64_audio_device *device) { ((headset *)device->context)->playing = false; }

static bool start_recording(dos64_audio_device *device)
{
    ((headset *)device->context)->recording = true;
    return true;
}

static void stop_recording(dos64_audio_device *device) { ((headset *)device->context)->recording = false; }

static void set_volume(dos64_audio_device *device, unsigned control, unsigned left, unsigned right)
{
    headset *h = device->context;

    if(control == DOS64_AUDIO_VOLUME_MASTER)
        h->volume = (left + right) / 2;
    else if(control == DOS64_AUDIO_VOLUME_MIC)
        h->mic = (left + right) / 2;
    else
        return;

    if(!h->gains_queued) h->gains_queued = dos64k_defer(apply_gains, h);
}

static void register_device(headset *h)
{
    h->device = (dos64_audio_device){.name        = h->name,
                                     .rate        = VOICE_RATE,
                                     .volumes     = 1u << DOS64_AUDIO_VOLUME_MASTER | 1u << DOS64_AUDIO_VOLUME_MIC,
                                     .input       = true,
                                     .context     = h,
                                     .start       = start_playing,
                                     .stop        = stop_playing,
                                     .start_input = start_recording,
                                     .stop_input  = stop_recording,
                                     .set_volume  = set_volume};

    if(dos64k_audio_register(&h->device) < 0)
    {
        dos64k_log("btaudio: no audio device left for %s", h->name);
        return;
    }

    h->registered = true;
    dos64k_log("btaudio: audio device %d, %s, the headset profile's", h->device.index, h->name);
}

// ----- The Headset profile on the DLC

static void hsp_send(void *context, const char *data, size_t length)
{
    headset *h = context;

    if(h->dlc_open) dos64k_bluetooth_rfcomm_send(h->dlc, data, length);
}

/** The headset's button, from AT+CKPD or AVRCP's PLAY and PAUSE: a key. */
static void press(headset *h)
{
    dos64k_keyboard_stuff(BUTTON_KEY);

    // A link refused is tried again at once: the user pressed the button RING asked for.
    if(h) h->sco_after = 0;
}

static void hsp_event(void *context, int event, int value)
{
    headset *h = context;
    unsigned percent;

    switch(event)
    {
        case HSP_EVENT_BUTTON:
            press(h);
            break;
        case HSP_EVENT_SPEAKER:
        case HSP_EVENT_MIC:
            percent = hsp_percent_of_gain(value);

            if(event == HSP_EVENT_SPEAKER)
                h->volume = percent;
            else
                h->mic = percent;

            if(h->registered)
                dos64k_audio_volume_changed(
                    &h->device, event == HSP_EVENT_SPEAKER ? DOS64_AUDIO_VOLUME_MASTER : DOS64_AUDIO_VOLUME_MIC,
                    percent, percent);
            break;
        default:
            break;
    }
}

static const hsp_ops profile_ops = {hsp_send, hsp_event};

static void dlc_opened(void *context, uint32_t dlc, uint32_t link, uint8_t channel, uint16_t mtu)
{
    headset *h = by_link(link);

    (void)context, (void)channel, (void)mtu;

    if(!h || (h->dlc_open && h->dlc != dlc))
    {
        dos64k_bluetooth_rfcomm_close(dlc);
        return;
    }

    // The headset's own, while DOS64's was being opened: the headset's taken.
    if(h->dlc && h->dlc != dlc) dos64k_bluetooth_rfcomm_close(h->dlc);

    h->dlc      = dlc;
    h->dlc_open = true;
    hsp_init(&h->ag, &profile_ops, h);
    dos64k_log("btaudio: %s: the headset profile's channel is open", h->name);
    apply_gains(h);
}

static void dlc_closed(void *context, uint32_t dlc, int reason)
{
    headset *h = by_dlc(dlc);

    (void)context;

    if(!h) return;

    dos64k_log("btaudio: %s: the headset profile's channel closed (%d)", h->name, reason);
    h->dlc       = 0;
    h->dlc_open  = false;
    h->dlc_after = dos64k_ticks() + RETRY_MS;
}

static void dlc_received(void *context, uint32_t dlc, const uint8_t *data, size_t length)
{
    headset *h = by_dlc(dlc);

    (void)context;

    if(h && h->dlc_open) hsp_input(&h->ag, data, length);
}

// ----- The synchronous link

static void voice_connected(void *context, uint32_t sco, int status)
{
    headset *h = by_sco(sco);

    (void)context;

    if(!h) return;

    h->sco_opening = false;

    if(!status)
    {
        hfp_rate_init(&h->down);
        hfp_rate_init(&h->up);
        hfp_voice_in_init(&h->in);
        h->sco_up       = true;
        h->sco_failures = 0;
        dos64k_log("btaudio: %s: voice link up", h->name);
        return;
    }

    dos64k_log("btaudio: %s: the voice link could not be set up (error %02x)", h->name, status & 0xFF);
    h->sco       = 0;
    h->sco_after = dos64k_ticks() + RETRY_MS;

    // Some headsets take the gateway's link only once their user answers: RING asks for the button.
    if(++h->sco_failures == 2 && h->dlc_open) hsp_ring(&h->ag);
}

static void voice_disconnected(void *context, uint32_t sco, uint8_t reason)
{
    headset *h = by_sco(sco);

    (void)context;

    if(!h) return;

    dos64k_log("btaudio: %s: voice link gone (reason %02x)", h->name, reason);
    h->sco_up      = false;
    h->sco         = 0;
    h->sco_opening = false;
    h->sco_after   = dos64k_ticks() + RETRY_MS;
}

/** The next samples to send, from the mixer, halved: in the controller's interrupt. */
static void voice_fill(void *context, uint32_t sco, uint8_t *data, size_t length)
{
    headset *h       = by_sco(sco);
    size_t   samples = length / 2;

    (void)context;

    if(!h || !h->registered || samples > SAMPLES_MAX) return;

    dos64k_audio_fill(&h->device, h->out_frames, (uint32_t)(2 * samples));

    size_t made = hfp_rate_down(&h->down, h->out_frames, 2 * samples, h->out_mono);

    memcpy(data, h->out_mono, (made < samples ? made : samples) * 2);
}

/** The samples received, doubled, for the streams that record: in the controller's interrupt. */
static void voice_received(void *context, uint32_t sco, const uint8_t *data, size_t length)
{
    headset *h = by_sco(sco);

    (void)context;

    if(!h || !h->registered || length / 2 >= SAMPLES_MAX) return;

    // The bytes are one stream, taken while nothing records too, so that their pairing is known when a stream starts.
    size_t samples = hfp_voice_in_take(&h->in, data, length, h->in_mono);

    if(!h->recording) return;

    size_t wide = hfp_rate_up(&h->up, h->in_mono, samples, h->in_wide);

    for(size_t i = 0; i < wide; i++) h->in_frames[2 * i] = h->in_frames[2 * i + 1] = h->in_wide[i];

    dos64k_audio_captured(&h->device, h->in_frames, (uint32_t)wide);
}

// ----- Housekeeping

static void release_hold(headset *h)
{
    if(!h->held) return;

    h->held = false;
    btaudio_hold(h->controller, h->address, false);
}

static void tick(void *unused)
{
    uint64_t now    = dos64k_ticks();
    int      output = dos64k_audio_chosen(false), input = dos64k_audio_chosen(true);

    (void)unused;

    for(int i = 0; i < HEADSETS; i++)
    {
        headset *h = &headsets[i];

        if(!h->used || !h->registered) continue;

        // The DLC, DOS64 opening it when the headset has not.
        if(h->link && h->has_hsp && !h->dlc && now >= h->dlc_after &&
           dos64k_bluetooth_rfcomm_open(&rfcomm, h->link, h->channel, &h->dlc) < 0)
        {
            h->dlc       = 0;
            h->dlc_after = now + RETRY_MS;
        }

        bool want = h->device.index == output || h->device.index == input || h->playing || h->recording;

        if(want && h->dlc_open && !h->sco && now >= h->sco_after)
        {
            // A2DP suspended first: headsets take one or the other.
            if(!h->held)
            {
                h->held = true;
                btaudio_hold(h->controller, h->address, true);
            }

            int r = dos64k_bluetooth_sco_open(&voice, h->link, DOS64_BLUETOOTH_SCO_CVSD, &h->sco);

            if(r < 0)
            {
                dos64k_log("btaudio: %s: no voice link (error %d)", h->name, -r);
                h->sco       = 0;
                h->sco_after = now + RETRY_MS;
            }
            else
                h->sco_opening = true;
        }
        else if(!want && h->sco && h->sco_up)
            dos64k_bluetooth_sco_close(h->sco);
        else if(!want && !h->sco)
            release_hold(h);
    }
}

// ----- btaudio.c's hooks

void headset_link_up(int controller, const uint8_t address[6], const char *name, uint32_t link)
{
    headset *h = by_address(controller, address);

    for(int i = 0; i < HEADSETS && !h; i++)
        if(!headsets[i].used)
        {
            h = &headsets[i];
            memset(h, 0, sizeof(*h));
            h->used       = true;
            h->controller = controller;
            h->volume = h->mic = 80;
            memcpy(h->address, address, 6);
            dos64k_format(h->name, sizeof(h->name), "%s (headset)", name);
        }

    if(!h) return;

    h->link      = link;
    h->dlc_after = dos64k_ticks() + 1500;  // A headset that called DOS64 may open the DLC itself first.

    if(h->looked || h->sdp_cid) return;

    static const uint16_t uuids[1]  = {SDP_UUID_HEADSET};
    static const uint32_t ranges[1] = {0x0000FFFF};

    if(!sdp_query_init(&h->query, h->records, sizeof(h->records), uuids, 1, ranges, 1, 600) ||
       dos64k_bluetooth_open(bt, link, SDP_PSM, &h->sdp_cid) < 0)
        h->sdp_cid = 0;
}

void headset_link_down(uint32_t link)
{
    headset *h = by_link(link);

    if(!h) return;

    h->link        = 0;
    h->sdp_cid     = 0;
    h->dlc         = 0;
    h->dlc_open    = false;
    h->sco         = 0;
    h->sco_up      = false;
    h->sco_opening = false;
    release_hold(h);
}

void headset_button(int controller, const uint8_t address[6]) { press(by_address(controller, address)); }

void headset_forget(int controller, const uint8_t address[6])
{
    headset *h = by_address(controller, address);

    if(!h) return;

    if(h->sco) dos64k_bluetooth_sco_close(h->sco);
    if(h->dlc) dos64k_bluetooth_rfcomm_close(h->dlc);
    if(h->registered) dos64k_audio_unregister(&h->device);

    h->used = false;
}

bool headset_opened(uint32_t link, uint16_t cid)
{
    headset *h = by_link(link);
    uint8_t  request[64];

    if(!h || cid != h->sdp_cid) return false;

    size_t n = sdp_query_request(&h->query, request, sizeof(request));

    if(n) dos64k_bluetooth_send(link, cid, request, n);

    return true;
}

bool headset_closed(uint32_t link, uint16_t cid)
{
    headset *h = by_link(link);

    if(!h || cid != h->sdp_cid) return false;

    // No answer: looked at again at the next connection.
    h->sdp_cid = 0;
    return true;
}

bool headset_received(uint32_t link, uint16_t cid, const uint8_t *data, size_t length)
{
    headset *h = by_link(link);
    uint8_t  request[64];

    if(!h || cid != h->sdp_cid) return false;

    int result = sdp_query_response(&h->query, data, length);

    if(result == SDP_QUERY_MORE)
    {
        size_t n = sdp_query_request(&h->query, request, sizeof(request));

        if(n) dos64k_bluetooth_send(link, cid, request, n);

        return true;
    }

    static const uint16_t classes[2] = {SDP_UUID_HEADSET_HS, SDP_UUID_HEADSET};
    sdp_element           lists;
    sdp_rfcomm_info       info;

    h->sdp_cid = 0;
    h->looked  = true;
    dos64k_bluetooth_close(link, cid);

    if(result != SDP_QUERY_DONE || !sdp_query_result(&h->query, &lists) ||
       !sdp_rfcomm_record(&lists, classes, 2, SDP_UUID_HEADSET, &info))
    {
        dos64k_log("btaudio: %s has no headset profile", h->name);
        return true;
    }

    h->has_hsp   = true;
    h->channel   = info.channel;
    h->dlc_after = dos64k_ticks() + 1500;
    dos64k_log("btaudio: %s: headset profile %u.%u on RFCOMM channel %u%s", h->name, info.version >> 8,
               info.version & 0xFF, info.channel, info.remote_volume ? ", with remote volume" : "");

    if(!h->registered) register_device(h);

    return true;
}

int headset_init(dos64_bluetooth_client *client)
{
    bt     = client;
    rfcomm = (dos64_bluetooth_rfcomm_client){
        .size = sizeof(rfcomm), .opened = dlc_opened, .closed = dlc_closed, .received = dlc_received};
    voice = (dos64_bluetooth_sco_client){.size         = sizeof(voice),
                                         .connected    = voice_connected,
                                         .disconnected = voice_disconnected,
                                         .fill         = voice_fill,
                                         .received     = voice_received};

    // DOS64's audio gateway, which headsets connect to: its RFCOMM channel and its record (HSP 1.2, 5.3).
    int channel = dos64k_bluetooth_rfcomm_listen(&rfcomm, 0);

    if(channel < 0) return channel;

    static const uint16_t classes[2] = {SDP_UUID_HEADSET_AG, SDP_UUID_GENERIC_AUDIO};
    uint8_t               record[128];
    size_t n = sdp_rfcomm_service(record, sizeof(record), classes, 2, (uint8_t)channel, SDP_UUID_HEADSET, 0x0102,
                                  "Voice Gateway", -1);
    int    r = n ? dos64k_bluetooth_sdp_add(record, n, &record_handle) : -DOS64_E_INVALID_DATA;

    if(r < 0)
    {
        dos64k_bluetooth_rfcomm_unlisten(&rfcomm, (uint8_t)channel);
        return r;
    }

    server_channel = (uint8_t)channel;
    dos64k_log("btaudio: the headset profile's audio gateway on RFCOMM channel %u", server_channel);

    if(dos64k_timer_add(TICK_MS, tick, NULL) < 0) return -DOS64_E_NOT_READY;

    return 0;
}