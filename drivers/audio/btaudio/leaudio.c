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
 * @file leaudio.c
 * @brief BTAUDIO.SYS's LE Audio headsets (D386): each an audio device of the mixer, "<name> (LE Audio)", that plays in
 * stereo and records from the microphone at once, over LC3 on LE's connected isochronous channels.
 *
 * A paired LE device whose appearance makes it a headset or a speaker is registered as the driver loads, or as it is
 * paired, so that MIXER can choose it while it is away; any other paired LE device that may play sound is asked once it
 * connects. Asking is the Basic Audio Profile's discovery (bap.c), over ATT once the kernel is done with it (the link
 * encrypted with the device's keys): a device without PACS and ASCS is let go, and so is the audio device of one that
 * was registered for its appearance.
 *
 * When the mixer plays or records on it, the device is connected if it is not (LE's connection, or the one the
 * kernel's background scan made, held), and bap.c takes its ASEs to streaming; the CIG and CISes it asks for are set up
 * through the kernel (leiso.c's commands), the ISO data paths set over HCI, input for the sound sent and output for the
 * microphone. A 5 ms timer reads the mixer at the SDU interval's pace (pace.c), encodes each channel's LC3 frame
 * (liblc3, between dos64k_fpu_begin() and dos64k_fpu_end()) and sends the SDUs; the microphone's SDUs are decoded at
 * the mixer's 48 kHz, a lost one concealed, and handed to the programs that record. While the device does not stream,
 * the mixer is read at the same pace and the sound dropped. When nothing plays or records, the ASEs are disabled and
 * the CISes disconnected, the CIG kept for the next time; it is removed as the device goes. The volume is Volume
 * Control's, both ways, when the device has it; otherwise the samples are scaled.
 */

#include "leaudio.h"

#include <dos64/syscalls.h>
#include <lc3.h>
#include <string.h>

#include "bap.h"
#include "leiso.h"
#include "pace.h"

#define HEADSETS     2
#define PAIRED_MAX   64
#define LOOK_MS      2000  ///< Between looks at the paired devices.
#define PUMP_MS      5
#define LEAD_MS      20   ///< SDUs sent ahead of the clock as a stream starts.
#define BEHIND_MS    100  ///< Late past this, SDUs are dropped instead of sent.
#define RECONNECT_MS 5000
#define ATT_WAIT_MS  30000  ///< ATT's transaction timeout.
#define OP_WAIT_MS   5000   ///< An ASE Control Point operation's notifications, waited for.
#define RATE         48000  ///< The mixer's rate for the device.
#define FRAME_MAX    480    ///< Samples of a 10 ms frame at 48 kHz.
#define SDU_MAX      320

/// Command tags: the headset's index in the high byte.
#define TAG_CIG        1
#define TAG_CREATE     2
#define TAG_PATH       3
#define TAG_REMOVE_CIG 4
#define TAG_DISCONNECT 5
#define TAG_PROBE_CIG  0xFF01
#define TAG_PROBE_PATH 0xFF02
#define TAG_PROBE_DONE 0xFF03
#define PROBE_CIG_ID   0xEE

typedef struct
{
    bool               used, registered, confirmed, probing;
    int                controller;
    uint8_t            address[6];  ///< Most significant byte first.
    uint8_t            type;        ///< DOS64_BLUETOOTH_ADDRESS_LE_PUBLIC or _LE_RANDOM.
    char               name[DOS64_BLUETOOTH_NAME_MAX + 12];
    dos64_audio_device device;

    // The connection and BAP.
    uint32_t link;
    bool     connected, running;
    uint64_t next_connect, att_sent, op_sent, retry_at, connected_at;
    bool     told_waiting;
    bap      bap;
    uint8_t  pdu[ATT_MTU_MAX];

    // The CIG and its CISes.
    uint8_t  cig_id;
    uint16_t cis[2];
    uint8_t  cis_count;
    bool     cig_set, cig_waiting, established[2], streaming;
    uint8_t  paths_waiting;

    // The stream.
    volatile bool         playing, recording, play_queued, volume_queued;
    volatile unsigned     left, right;
    pace                  pace;
    uint16_t              sequence;
    uint32_t              sent, dropped;
    lc3_encoder_t         encoder[2];
    lc3_decoder_t         decoder;
    lc3_encoder_mem_48k_t encoder_memory[2];
    lc3_decoder_mem_48k_t decoder_memory;
    int16_t               pcm[FRAME_MAX * 2];
    int16_t               mic[FRAME_MAX * 2];
    uint8_t               sdu[2][SDU_MAX];
} headset;

static headset                 headsets[HEADSETS];
static dos64_bluetooth_client *client;
static dos64_bluetooth_paired  paired[PAIRED_MAX];
static int                     pump_timer = -1;
static uint64_t                last_look;
static bool                    quiet_load, loading = true;
static uint16_t                probe_handle;
static uint8_t                 probed;  ///< The controllers whose isochronous channels were told, a bit each.
static int                     probe_controller;

static void bap_event(void *context, bap *b, int event);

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

static uint32_t tag_of(const headset *h, uint32_t kind) { return (uint32_t)(h - headsets) << 8 | kind; }

static void command(headset *h, uint16_t opcode, const uint8_t *parameters, size_t length, uint32_t kind)
{
    int status =
        dos64k_bluetooth_iso_command(client, h->controller, opcode, parameters, (uint8_t)length, tag_of(h, kind));

    if(status < 0) dos64k_log("btaudio: %s: command %04x not queued (%d)", h->name, opcode, -status);
}

// ----- The connection

static void forget_cig(headset *h)
{
    h->cig_set = h->cig_waiting = h->streaming = false;
    h->established[0] = h->established[1] = false;
    h->cis_count                          = 0;
    h->paths_waiting                      = 0;
}

static void release_link(headset *h)
{
    if(h->link) dos64k_bluetooth_release(client, h->link);

    if(h->cig_set && h->connected)
    {
        uint8_t p[1];

        command(h, LEISO_REMOVE_CIG, p, leiso_remove_cig(p, h->cig_id), TAG_REMOVE_CIG);
    }

    h->link      = 0;
    h->connected = false;
    h->running   = false;
    forget_cig(h);
}

static void connect(headset *h, uint64_t now)
{
    dos64_bluetooth_address to = {.type = h->type};
    uint32_t                link;

    if(h->link) return;

    memcpy(to.address, h->address, 6);

    int status = dos64k_bluetooth_connect(client, h->controller, &to, &link);

    if(status < 0)
    {
        h->next_connect = now + (status == -DOS64_E_WOULD_BLOCK ? 1000 : RECONNECT_MS);
        return;
    }

    h->link         = link;
    h->next_connect = 0;
}

// ----- The mixer's side, which may come with interrupts off: deferred work does the rest

static void apply_play(void *context);
static void apply_volume(void *context);

static void queue_play(headset *h)
{
    if(!h->play_queued) h->play_queued = dos64k_defer(apply_play, h);
}

static bool start_playing(dos64_audio_device *device)
{
    headset *h = device->context;

    h->playing = true;
    queue_play(h);
    return true;
}

static void stop_playing(dos64_audio_device *device)
{
    headset *h = device->context;

    h->playing = false;
    queue_play(h);
}

static bool start_recording(dos64_audio_device *device)
{
    headset *h = device->context;

    h->recording = true;
    queue_play(h);
    return true;
}

static void stop_recording(dos64_audio_device *device)
{
    headset *h = device->context;

    h->recording = false;
    queue_play(h);
}

static void set_volume(dos64_audio_device *device, unsigned control, unsigned left, unsigned right)
{
    headset *h = device->context;

    if(control != DOS64_AUDIO_VOLUME_MASTER) return;

    h->left  = left;
    h->right = right;

    if(!h->volume_queued) h->volume_queued = dos64k_defer(apply_volume, h);
}

// ----- The codec

/** Sets the encoders and the decoder up for the configuration chosen: false when liblc3 refuses it. */
static bool setup_codec(headset *h)
{
    const bap_config *c  = &h->bap.config;
    bool              ok = dos64k_fpu_begin();

    if(!ok) return false;

    for(unsigned i = 0; i < 2; i++)
    {
        h->encoder[i] = lc3_setup_encoder((int)c->duration, (int)c->rate, RATE, &h->encoder_memory[i]);
        ok            = ok && h->encoder[i];
    }

    h->decoder =
        c->source_rate ? lc3_setup_decoder((int)c->duration, (int)c->source_rate, RATE, &h->decoder_memory) : NULL;
    dos64k_fpu_end();
    return ok;
}

/** The samples of a frame at the mixer's rate. */
static unsigned frame_samples(const headset *h) { return h->bap.config.duration == 7500 ? 360 : 480; }

/** Reads a frame from the mixer, scaled when the device has no volume of its own. */
static void fill(headset *h)
{
    unsigned n = frame_samples(h);

    dos64k_audio_fill(&h->device, h->pcm, n);

    if(h->bap.has_volume) return;

    uint32_t left = h->left * h->left * 65536u / 10000u, right = h->right * h->right * 65536u / 10000u;

    if(left == 65536 && right == 65536) return;

    for(unsigned f = 0; f < n; f++)
    {
        h->pcm[2 * f]     = (int16_t)(h->pcm[2 * f] * (int32_t)left >> 16);
        h->pcm[2 * f + 1] = (int16_t)(h->pcm[2 * f + 1] * (int32_t)right >> 16);
    }
}

/** Encodes the frame read and sends its SDUs: one a CIS. */
static void send_frame(headset *h)
{
    const bap_config *c        = &h->bap.config;
    unsigned          n        = frame_samples(h);
    uint16_t          sequence = h->sequence++;

    if(!h->streaming || !h->encoder[0] || !h->encoder[1]) return;

    if(c->channels == 1)
        for(unsigned f = 0; f < n; f++) h->pcm[2 * f] = (int16_t)((h->pcm[2 * f] + h->pcm[2 * f + 1]) / 2);

    if(!dos64k_fpu_begin())
    {
        h->dropped++;
        return;
    }

    // Both channels in one SDU, the left's frame first; or each on its own CIS; or mono.
    if(c->channels == 2 && c->cises == 1)
    {
        lc3_encode(h->encoder[0], LC3_PCM_FORMAT_S16, h->pcm, 2, c->octets, h->sdu[0]);
        lc3_encode(h->encoder[1], LC3_PCM_FORMAT_S16, h->pcm + 1, 2, c->octets, h->sdu[0] + c->octets);
    }
    else
    {
        lc3_encode(h->encoder[0], LC3_PCM_FORMAT_S16, h->pcm, 2, c->octets, h->sdu[0]);

        if(c->cises == 2) lc3_encode(h->encoder[1], LC3_PCM_FORMAT_S16, h->pcm + 1, 2, c->octets, h->sdu[1]);
    }

    dos64k_fpu_end();

    for(unsigned i = 0; i < c->cises && i < h->cis_count; i++)
        if(dos64k_bluetooth_iso_send(h->controller, h->cis[i], sequence, h->sdu[i], c->sdu[i]) < 0)
            h->dropped++;
        else
            h->sent++;
}

static void pump(void *unused)
{
    uint64_t now  = dos64k_ticks();
    bool     some = false;

    (void)unused;

    for(int i = 0; i < HEADSETS; i++)
    {
        headset *h = &headsets[i];
        unsigned drop;

        if(!h->used || !h->registered || !h->playing) continue;

        some = true;

        unsigned frames = pace_due(&h->pace, now, 8, &drop);

        // What is late is read and dropped, its sequence numbers passed: the mixer keeps its pace.
        for(unsigned d = 0; d < drop; d++)
        {
            fill(h);
            h->sequence++;
        }

        for(unsigned f = 0; f < frames; f++)
        {
            fill(h);
            send_frame(h);
        }
    }

    if(!some && pump_timer >= 0)
    {
        dos64k_timer_remove(pump_timer);
        pump_timer = -1;
    }
}

// ----- The stream

static void bap_send(headset *h, size_t n)
{
    if(!n) return;

    if(dos64k_bluetooth_att_send(h->link, h->pdu, n) < 0) dos64k_log("btaudio: %s: an ATT PDU could not go", h->name);

    h->att_sent = dos64k_ticks();

    if(h->bap.waiting_op) h->op_sent = h->att_sent;
}

static void bap_go(headset *h) { bap_send(h, bap_poll(&h->bap, h->pdu)); }

static void apply_play(void *context)
{
    headset *h   = context;
    uint64_t now = dos64k_ticks();
    bool     on  = h->playing || h->recording;

    h->play_queued = false;

    if(h->playing)
    {
        pace_start(&h->pace, RATE, h->bap.ready ? frame_samples(h) : 480, LEAD_MS, BEHIND_MS, now);

        if(pump_timer < 0) pump_timer = dos64k_timer_add(PUMP_MS, pump, NULL);
    }

    if(on && !h->link) connect(h, now);

    if(h->running && h->bap.ready)
    {
        bap_want(&h->bap, on);
        bap_go(h);
    }
}

static void apply_volume(void *context)
{
    headset *h = context;

    h->volume_queued = false;

    if(!h->running || !h->bap.has_volume) return;

    unsigned percent = (h->left > h->right ? h->left : h->right);

    bap_set_volume(&h->bap, (uint8_t)(percent * 255 / 100));
    bap_go(h);
}

static void begin_streaming(headset *h)
{
    // The codec, if the vector registers were taken when the device was found.
    if(!h->encoder[0] && !setup_codec(h)) dos64k_log("btaudio: %s: LC3 could not be set up", h->name);

    h->streaming = true;
    h->sent = h->dropped = 0;
    pace_start(&h->pace, RATE, frame_samples(h), LEAD_MS, BEHIND_MS, dos64k_ticks());
    dos64k_log("btaudio: %s streams: LC3 at %u Hz, %u us, %u bytes, %u channel(s) on %u CIS%s", h->name,
               h->bap.config.rate, h->bap.config.duration, h->bap.config.octets, h->bap.config.channels,
               h->bap.config.cises, h->bap.config.source_rate ? ", with the microphone" : "");
}

static void end_streaming(headset *h)
{
    if(h->streaming) dos64k_log("btaudio: %s: stream ended, %u SDUs sent, %u dropped", h->name, h->sent, h->dropped);

    h->streaming = false;
}

static bool register_headset(headset *h);

static void bap_event(void *context, bap *b, int event)
{
    headset *h = context;
    uint8_t  p[LEISO_PARAMETERS_MAX];

    switch(event)
    {
        case BAP_EVENT_READY:
            h->confirmed = true;
            dos64k_log("btaudio: %s: LE Audio, %u sink ASE(s)%s%s, %u kHz", h->name, b->config.sink_ases,
                       b->config.source_rate ? ", a microphone" : "", b->has_volume ? ", volume control" : "",
                       b->config.rate / 1000);

            if(b->size > 1)
                dos64k_log("btaudio: %s is member %u of a set of %u: only this one plays", h->name, b->rank, b->size);

            if(!setup_codec(h)) dos64k_log("btaudio: %s: LC3 could not be set up", h->name);

            if(!h->registered && !register_headset(h)) return;

            bap_want(b, h->playing || h->recording);
            break;
        case BAP_EVENT_FAILED:
            if(b->error == BAP_ERROR_NOT_LE_AUDIO || b->error == BAP_ERROR_NO_CONFIG)
            {
                dos64k_log("btaudio: %s: no LE Audio DOS64 takes (%02x)", h->name, b->error);

                if(h->registered) dos64k_audio_unregister(&h->device);

                release_link(h);
                h->used = false;
                return;
            }

            // Asked again later, as when the link is encrypted after all.
            dos64k_log("btaudio: %s: LE Audio's set-up failed: ATT error %02x", h->name, b->error);
            h->running  = false;
            h->retry_at = dos64k_ticks() + 10000;
            break;
        case BAP_EVENT_CIG:
        {
            bap_cig_params cig;

            bap_cig(b, &cig);
            h->cig_waiting = true;
            command(h, LEISO_SET_CIG, p, leiso_set_cig(p, h->cig_id, &cig), TAG_CIG);
            break;
        }
        case BAP_EVENT_CIS:
        {
            int      acl = dos64k_bluetooth_link_handle(h->link);
            uint16_t acls[2];

            if(acl < 0 || !h->cis_count) break;

            acls[0] = acls[1] = (uint16_t)acl;
            command(h, LEISO_CREATE_CIS, p, leiso_create_cis(p, h->cis_count, h->cis, acls), TAG_CREATE);
            break;
        }
        case BAP_EVENT_STREAMING:
            begin_streaming(h);
            break;
        case BAP_EVENT_STOPPED:
            end_streaming(h);

            for(unsigned i = 0; i < h->cis_count; i++)
                if(h->established[i])
                    command(h, LEISO_DISCONNECT, p, leiso_disconnect(p, h->cis[i], 0x13), TAG_DISCONNECT);

            break;
        case BAP_EVENT_RELEASED:
            if(h->cig_set) command(h, LEISO_REMOVE_CIG, p, leiso_remove_cig(p, h->cig_id), TAG_REMOVE_CIG);

            forget_cig(h);
            break;
        case BAP_EVENT_VOLUME:
        {
            unsigned percent = b->mute ? 0 : (b->volume * 100u + 127) / 255;

            h->left = h->right = percent;

            if(h->registered) dos64k_audio_volume_changed(&h->device, DOS64_AUDIO_VOLUME_MASTER, percent, percent);

            break;
        }
        case BAP_EVENT_REFUSED:
            dos64k_log("btaudio: %s refused an ASE operation (response %02x)", h->name, b->error);
            end_streaming(h);
            break;
        default:
            break;
    }
}

// ----- The kernel's callbacks

static void on_command(void *context, uint32_t tag, int status, const uint8_t *reply, size_t length)
{
    (void)context;

    if(tag >> 8 == 0xFF)
    {
        // The controller's test as the driver loads: a CIG set up, a data path tried on its CIS, the CIG removed.
        uint8_t  p[LEISO_PARAMETERS_MAX];
        uint8_t  cig;
        uint16_t handle;

        if(status < 0)
        {
            // Not sent, as the controller was started again: tried again once it is on.
            probed &= (uint8_t)~(1u << probe_controller);
            probe_handle = 0;
            return;
        }

        if(tag == TAG_PROBE_CIG)
        {
            if(status || leiso_cig_handles(reply, length, &cig, &handle, 1) < 1)
            {
                dos64k_log("btaudio: LE Audio: the controller refused a CIG (error %02x)", status & 0xFF);
                return;
            }

            probe_handle = handle;
            dos64k_log("btaudio: LE Audio: CIG %02x set up, CIS handle %03x", cig, handle);
            dos64k_bluetooth_iso_command(client, probe_controller, LEISO_SETUP_PATH, p,
                                         (uint8_t)leiso_setup_path(p, handle, LEISO_INPUT), TAG_PROBE_PATH);
        }
        else if(tag == TAG_PROBE_PATH)
        {
            dos64k_log("btaudio: LE Audio: ISO data path over HCI on CIS %03x before it is established: error %02x",
                       probe_handle, status & 0xFF);
            dos64k_bluetooth_iso_command(client, probe_controller, LEISO_REMOVE_CIG, p,
                                         (uint8_t)leiso_remove_cig(p, PROBE_CIG_ID), TAG_PROBE_DONE);
        }
        else
            dos64k_log("btaudio: LE Audio: CIG removed (error %02x)", status & 0xFF);

        return;
    }

    unsigned index = tag >> 8;

    if(index >= HEADSETS || !headsets[index].used) return;

    headset *h = &headsets[index];

    switch(tag & 0xFF)
    {
        case TAG_CIG:
        {
            uint8_t cig;
            int     n = status ? -1 : leiso_cig_handles(reply, length, &cig, h->cis, 2);

            h->cig_waiting = false;

            if(n < 1)
            {
                dos64k_log("btaudio: %s: the controller refused the CIG (error %02x)", h->name, status & 0xFF);
                bap_want(&h->bap, false);
                break;
            }

            h->cis_count = (uint8_t)n;
            h->cig_set   = true;
            bap_cig_set(&h->bap, cig);
            break;
        }
        case TAG_CREATE:
            if(status) dos64k_log("btaudio: %s: LE Create CIS failed (error %02x)", h->name, status & 0xFF);
            break;
        case TAG_PATH:
            if(status) dos64k_log("btaudio: %s: an ISO data path failed (error %02x)", h->name, status & 0xFF);

            if(h->paths_waiting && !--h->paths_waiting) bap_cis_up(&h->bap, true);
            break;
        default:
            break;
    }

    if(h->running) bap_go(h);
}

/** Every CIS established: their data paths set, the sound's in, the microphone's out. */
static void set_paths(headset *h)
{
    uint8_t p[16];

    h->paths_waiting = 0;

    for(unsigned i = 0; i < h->cis_count; i++)
    {
        command(h, LEISO_SETUP_PATH, p, leiso_setup_path(p, h->cis[i], LEISO_INPUT), TAG_PATH);
        h->paths_waiting++;
    }

    if(h->bap.config.source_rate)
    {
        command(h, LEISO_SETUP_PATH, p, leiso_setup_path(p, h->cis[0], LEISO_OUTPUT), TAG_PATH);
        h->paths_waiting++;
    }
}

static void on_iso_event(void *context, int controller, const uint8_t *event, size_t length)
{
    leiso_cis cis;
    uint16_t  handle;
    uint8_t   reason;

    (void)context;

    for(int i = 0; i < HEADSETS; i++)
    {
        headset *h = &headsets[i];

        if(!h->used || h->controller != controller) continue;

        for(unsigned c = 0; c < h->cis_count; c++)
        {
            if(leiso_cis_established(event, length, &cis) && cis.handle == h->cis[c])
            {
                if(cis.status)
                {
                    dos64k_log("btaudio: %s: CIS %u not established (error %02x)", h->name, c, cis.status);
                    bap_want(&h->bap, false);
                    continue;
                }

                h->established[c] = true;
                dos64k_log("btaudio: %s: CIS %u established: latency %u us, ISO interval %u, NSE %u", h->name, c,
                           cis.latency_c_to_p, cis.iso_interval, cis.nse);

                bool all = true;

                for(unsigned k = 0; k < h->cis_count; k++) all &= h->established[k];

                if(all) set_paths(h);
            }
            else if(leiso_disconnected(event, length, &handle, &reason) && handle == h->cis[c])
            {
                h->established[c] = false;
                end_streaming(h);
                bap_cis_up(&h->bap, false);
            }
        }

        if(h->running) bap_go(h);
    }
}

static void on_iso_received(void *context, int controller, uint16_t handle, uint16_t sequence, uint8_t status,
                            const uint8_t *sdu, size_t length)
{
    (void)context;
    (void)sequence;

    for(int i = 0; i < HEADSETS; i++)
    {
        headset *h = &headsets[i];

        if(!h->used || h->controller != controller || !h->cis_count || h->cis[0] != handle || !h->decoder) continue;

        if(!h->recording || !h->registered) return;

        unsigned n = frame_samples(h);

        if(!dos64k_fpu_begin()) return;

        // A lost SDU, or one of another length, is concealed from the frames before it.
        bool good = status == 0 && length == h->bap.config.source_octets;

        lc3_decode(h->decoder, good ? sdu : NULL, good ? (int)length : 0, LC3_PCM_FORMAT_S16, h->mic, 2);
        dos64k_fpu_end();

        for(unsigned f = 0; f < n; f++) h->mic[2 * f + 1] = h->mic[2 * f];

        dos64k_audio_captured(&h->device, h->mic, n);
        return;
    }
}

static void on_att(void *context, uint32_t link, const uint8_t *pdu, size_t length)
{
    headset *h = by_link(link);

    (void)context;

    if(!h || !h->running) return;

    bap_send(h, bap_receive(&h->bap, pdu, length, h->pdu));
}

// ----- Devices

static void announce(const headset *h)
{
    dos64k_log("btaudio: audio device %d, %s", h->device.index, h->name);

    if(loading && !quiet_load) dos64k_print("BTAUDIO.SYS: audio device %d, %s", h->device.index, h->name);
}

static bool register_headset(headset *h)
{
    h->device = (dos64_audio_device){.name        = h->name,
                                     .rate        = RATE,
                                     .volumes     = 1u << DOS64_AUDIO_VOLUME_MASTER,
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
        return false;
    }

    h->registered = true;
    announce(h);
    return true;
}

static headset *add(int controller, const dos64_bluetooth_device *d)
{
    for(int i = 0; i < HEADSETS; i++)
        if(!headsets[i].used)
        {
            headset *h = &headsets[i];

            memset(h, 0, sizeof(*h));
            h->used       = true;
            h->controller = controller;
            h->type       = d->flags & DOS64_BLUETOOTH_DEVICE_RANDOM ? DOS64_BLUETOOTH_ADDRESS_LE_RANDOM
                                                                     : DOS64_BLUETOOTH_ADDRESS_LE_PUBLIC;
            h->cig_id     = (uint8_t)(i + 1);
            h->left = h->right = 80;
            memcpy(h->address, d->address, 6);
            dos64k_format(h->name, sizeof(h->name), "%s (LE Audio)", d->name[0] ? d->name : "Bluetooth");
            return h;
        }

    return NULL;
}

static bool may_play(uint8_t kind)
{
    switch(kind)
    {
        case DOS64_BLUETOOTH_KIND_KEYBOARD:
        case DOS64_BLUETOOTH_KIND_MOUSE:
        case DOS64_BLUETOOTH_KIND_COMBO:
        case DOS64_BLUETOOTH_KIND_GAMEPAD:
        case DOS64_BLUETOOTH_KIND_TABLET:
        case DOS64_BLUETOOTH_KIND_REMOTE:
        case DOS64_BLUETOOTH_KIND_INPUT:
        case DOS64_BLUETOOTH_KIND_PHONE:
        case DOS64_BLUETOOTH_KIND_COMPUTER:
        case DOS64_BLUETOOTH_KIND_WATCH:
        case DOS64_BLUETOOTH_KIND_TAG:
        case DOS64_BLUETOOTH_KIND_HEALTH:
            return false;
        default:
            return true;
    }
}

/** Over LE: a device heard advertising, or paired at an LE address. */
static bool over_le(const dos64_bluetooth_device *d)
{ return (d->flags & DOS64_BLUETOOTH_DEVICE_LE) || (d->flags & DOS64_BLUETOOTH_DEVICE_RANDOM); }

static void look_at_paired(void)
{
    int  count          = dos64k_bluetooth_paired(paired, PAIRED_MAX);
    bool seen[HEADSETS] = {false};

    if(count < 0) return;

    if(count > PAIRED_MAX) count = PAIRED_MAX;

    for(int i = 0; i < count; i++)
    {
        const dos64_bluetooth_device *d = &paired[i].device;
        headset                      *h = by_address(paired[i].controller, d->address);

        if(h)
        {
            seen[h - headsets] = true;
            continue;
        }

        // Headphones, earbuds and speakers by their appearance: an audio device at once, confirmed when asked.
        if(!over_le(d) || (d->kind != DOS64_BLUETOOTH_KIND_HEADSET && d->kind != DOS64_BLUETOOTH_KIND_SPEAKER))
            continue;

        if(!(h = add(paired[i].controller, d))) break;

        seen[h - headsets] = true;

        if(!register_headset(h)) h->used = false;
    }

    for(int i = 0; i < HEADSETS; i++)
        if(headsets[i].used && !headsets[i].probing && !seen[i])
        {
            dos64k_log("btaudio: %s is no longer paired", headsets[i].name);

            if(headsets[i].registered) dos64k_audio_unregister(&headsets[i].device);

            release_link(&headsets[i]);
            headsets[i].used = false;
        }
}

/**
 * Tells each controller's isochronous channels in the log, once it is on; the first that has them is tried with a CIG
 * of BAP's 48_4 setting (10 ms, 240 bytes to the device and 80 from it on one CIS), a data path, and the CIG removed.
 */
static void look_at_controllers(void)
{
    for(int i = 0; i < 8; i++)
    {
        dos64_bluetooth_le_info info = {.size = sizeof(info)};

        if(dos64k_bluetooth_le_info(i, &info) < 0) break;

        bool central = info.features[DOS64_BLUETOOTH_LE_CIS_CENTRAL / 8] & (1u << (DOS64_BLUETOOTH_LE_CIS_CENTRAL % 8));

        // Not started yet: its features are not read.
        if((probed & (1u << i)) || (!info.features[0] && !info.features[1])) continue;

        probed |= (uint8_t)(1u << i);
        dos64k_log("btaudio: controller %d: %s, %u ISO buffers of %u bytes%s", i,
                   central ? "CIS central" : "no CIS central, no LE Audio", info.iso_packets, info.iso_mtu,
                   central && !info.iso_host ? ", isochronous channels not taken" : "");

        if(!central || !info.iso_host || probe_handle) continue;

        bap_cig_params cig = {
            .interval       = 10000,
            .phy            = 2,
            .rtn            = 2,
            .source_rtn     = 2,
            .latency        = 20,
            .source_latency = 20,
            .count          = 1,
            .sdu            = {240, 0},
            .source_sdu     = { 80, 0}
        };
        uint8_t p[LEISO_PARAMETERS_MAX];

        probe_handle     = 0xFFFF;
        probe_controller = i;
        dos64k_bluetooth_iso_command(client, i, LEISO_SET_CIG, p, (uint8_t)leiso_set_cig(p, PROBE_CIG_ID, &cig),
                                     TAG_PROBE_CIG);
    }
}

// ----- The interface

bool leaudio_connected(uint32_t link, int status)
{
    headset *h = by_link(link);

    if(!h) return false;

    if(status)
    {
        h->link         = 0;
        h->next_connect = (h->playing || h->recording) ? dos64k_ticks() + RECONNECT_MS : 0;

        if(h->probing) h->used = false;

        return true;
    }

    h->connected    = true;
    h->connected_at = dos64k_ticks();
    h->told_waiting = false;
    dos64k_log("btaudio: %s connected", h->name);
    return true;
}

void leaudio_link(uint32_t link, bool up, uint8_t reason)
{
    if(!up)
    {
        headset *h = by_link(link);

        if(!h) return;

        dos64k_log("btaudio: %s disconnected (reason %02x)", h->name, reason);
        end_streaming(h);
        h->link = 0;  // Gone: nothing to let go, and the controller forgot the CIG with it.
        forget_cig(h);
        release_link(h);
        h->next_connect = (h->playing || h->recording) ? dos64k_ticks() + RECONNECT_MS : 0;

        if(h->probing) h->used = false;

        return;
    }

    dos64_bluetooth_link info;

    if(by_link(link) || !dos64k_bluetooth_link_info(link, &info) || info.type == DOS64_BLUETOOTH_ADDRESS_BREDR) return;

    headset *h = by_address(info.controller, info.address);

    if(!h)
    {
        // A paired LE device that may play sound, connected by someone else (the background scan): asked.
        int count = dos64k_bluetooth_paired(paired, PAIRED_MAX);

        for(int i = 0; i < count && i < PAIRED_MAX && !h; i++)
            if(paired[i].controller == info.controller && !memcmp(paired[i].device.address, info.address, 6) &&
               may_play(paired[i].device.kind) && (h = add(info.controller, &paired[i].device)))
                h->probing = true;

        if(!h) return;
    }

    if(!h->link) connect(h, dos64k_ticks());
}

void leaudio_housekeeping(uint64_t now)
{
    if(now >= last_look + LOOK_MS)
    {
        last_look = now;
        look_at_controllers();
        look_at_paired();
    }

    for(int i = 0; i < HEADSETS; i++)
    {
        headset *h = &headsets[i];

        if(!h->used) continue;

        // LE Audio's discovery, once the kernel is done with ATT on the link.
        if(h->connected && !h->running && now >= h->retry_at)
        {
            int mtu = dos64k_bluetooth_att_mtu(h->link);

            if(mtu > 0)
            {
                h->running = true;
                bap_init(&h->bap, (uint16_t)mtu, bap_event, h);
                bap_send(h, bap_start(&h->bap, h->pdu));
            }
            else if(!mtu && !h->told_waiting && now > h->connected_at + 15000)
            {
                // The link is not encrypted, as when the device was paired over BR/EDR only: LE Audio needs LE's keys.
                h->told_waiting = true;
                dos64k_log("btaudio: %s: not encrypted over LE yet; pair it over LE for LE Audio", h->name);
            }
        }

        if(h->running && gatt_busy(&h->bap.gatt) && now > h->att_sent + ATT_WAIT_MS)
        {
            dos64k_log("btaudio: %s did not answer ATT in time", h->name);
            bap_timeout(&h->bap);
        }
        else if(h->running && h->bap.waiting_op && h->op_sent && now > h->op_sent + OP_WAIT_MS)
        {
            dos64k_log("btaudio: %s did not answer an ASE operation", h->name);
            bap_timeout(&h->bap);
        }

        if(h->running) bap_go(h);

        if(!h->link && h->next_connect && now >= h->next_connect) connect(h, now);
    }
}

bool leaudio_any(void)
{
    for(int i = 0; i < HEADSETS; i++)
        if(headsets[i].registered) return true;

    return false;
}

void leaudio_init(dos64_bluetooth_client *c, bool quiet)
{
    client          = c;
    quiet_load      = quiet;
    c->command      = on_command;
    c->iso_event    = on_iso_event;
    c->iso_received = on_iso_received;
    c->att          = on_att;

    look_at_controllers();
    look_at_paired();
    loading = false;
}