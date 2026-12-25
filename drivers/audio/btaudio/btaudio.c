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
 * @file btaudio.c
 * @brief BTAUDIO.SYS: Bluetooth headphones and speakers as DOS64 audio devices, through A2DP and AVRCP (D378).
 *
 *     DEVICE=C:\DOS64\BTAUDIO.SYS [/Q]
 *
 * A loadable driver over the kernel's Bluetooth layer (driver.h's dos64k_bluetooth_* functions). Each paired device
 * that plays sound is an audio device of the kernel's mixer (D163), named after it, at 48 kHz: the headphones,
 * headsets and speakers paired are registered as the driver loads or as they are paired, and any other paired device
 * that connects is asked by SDP whether it is an A2DP sink. A device is connected as it is registered and when the
 * mixer plays on it, its SDP record read, and its stream set up with AVDTP (a2dp.c): discovered, configured with SBC
 * as avdtp.c chooses, opened, then started as the mixer plays and suspended as it stops. While it streams, a timer
 * reads the mixer at the stream's pace (pace.c), encodes SBC frames (sbc.c) and sends them in media packets as long as
 * the media channel's MTU takes; a packet the controller's queue cannot take is dropped, so that a slow radio never
 * delays the sound. The volume is AVRCP's absolute volume when the device has it, its own changes coming back to
 * MIXER; otherwise the samples are scaled. A device that goes away leaves its audio device registered and silent,
 * the mixer read at its pace still, and is called again every few seconds while something plays on it.
 * A headset's voice is a device of its own, "(headset)", through the Headset profile (headset.c, D383): chosen in
 * MIXER, it holds the A2DP stream suspended while it has the voice link. LE Audio headsets are leaudio.c's (D386): an
 * audio device each, beside the A2DP one, over LC3 and LE's isochronous channels. /Q leaves out the announcements.
 */

#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <drvargs/drvargs.h>
#include <stdint.h>
#include <string.h>

#include "a2dp.h"
#include "avdtp.h"
#include "avrcp.h"
#include "headset.h"
#include "leaudio.h"
#include "pace.h"
#include "sbc.h"
#include "sdp.h"

#define SINKS         4     ///< As many as the kernel has audio devices.
#define PAIRED_MAX    64    ///< DOS64_BLUETOOTH_PAIRED_MAX.
#define HOUSEKEEPING  1000  ///< Milliseconds between looks at the paired devices, the reconnections and timeouts.
#define PUMP_MS       5     ///< The timer that sends media packets, while something plays.
#define LEAD_MS       40    ///< Sent ahead of the clock as a stream starts.
#define BEHIND_MS     200   ///< Late past this, media packets are dropped instead of sent.
#define BACKLOG       4     ///< Media packets queued for the controller at most.
#define RECONNECT_MS  5000  ///< Between calls to a device gone while something plays on it.
#define AVRCP_WAIT_MS 3000  ///< An AVRCP command's answer, waited for.
#define SDP_BUFFER    2048
#define PACKET_MAX    1024                      ///< An L2CAP SDU, as the kernel's channels take.
#define FRAMES_MAX    (15 * SBC_FRAME_SAMPLES)  ///< A media packet's frames of PCM at most.

/** A paired device that plays sound, or one being asked whether it does. */
typedef struct
{
    bool               used;
    bool               registered;  ///< An audio device of the mixer.
    bool               confirmed;   ///< Its SDP record says it is an A2DP sink.
    bool               probing;     ///< Not registered: asked by SDP, as it connected.
    int                controller;
    uint8_t            address[6];  ///< Most significant byte first.
    char               name[DOS64_BLUETOOTH_NAME_MAX + 1];
    dos64_audio_device device;

    // The connection and its channels.
    uint32_t link;
    bool     connected;
    uint64_t next_connect;  ///< When to call it again, 0 for not now.
    uint64_t signal_after;  ///< A device that called DOS64 may open AVDTP itself: DOS64 waits until then.
    uint16_t sdp_cid, signal_cid, media_cid, control_cid;
    bool     signal_open, control_open;
    uint16_t media_mtu, control_mtu;
    uint16_t avdtp_psm, avdtp_version;

    // SDP.
    sdp_query query;
    uint8_t   records[SDP_BUFFER];

    // A2DP.
    a2dp_stream   a2dp;
    sbc_encoder   encoder;
    avdtp_media   media;
    size_t        frame_length;
    unsigned      frames_per_packet;
    volatile bool playing;  ///< The mixer plays on it.
    bool          held;     ///< Its headset device has the voice link: the stream stays suspended (D383).
    bool          streaming;
    pace          pace;
    uint32_t      sent, dropped_busy;  ///< Media packets, this stream.

    // AVRCP's absolute volume.
    bool              absolute;
    bool              avrcp_pending, notified;
    uint8_t           avrcp_label, pending_label, notify_label, pending_pdu;
    uint64_t          avrcp_deadline;
    uint8_t           volume_wanted, volume_set;  ///< 0 to 127; volume_set 0xFF until the device has one.
    volatile unsigned left, right;                ///< The mixer's master volume, 0 to 100.
    volatile bool     volume_queued, play_queued;
    avrcp_button      button;  ///< Its PLAY and PAUSE, the headset's button (D383).

    int16_t pcm[FRAMES_MAX * 2];
    uint8_t frames[15 * SBC_FRAME_MAX];
    uint8_t packet[PACKET_MAX];
} sink;

static sink                   sinks[SINKS];
static dos64_bluetooth_paired paired[PAIRED_MAX];
static dos64_bluetooth_client client;
static int                    pump_timer = -1;
static bool                   quiet, loading = true;

static void           sink_send_signal(void *context, const uint8_t *packet, size_t length);
static void           sink_event(void *context, int event);
static const a2dp_ops stream_ops = {sink_send_signal, sink_event};

// ----- Finding

static sink *by_link(uint32_t link)
{
    for(int i = 0; i < SINKS; i++)
        if(link && sinks[i].used && sinks[i].link == link) return &sinks[i];

    return NULL;
}

static sink *by_address(int controller, const uint8_t address[6])
{
    for(int i = 0; i < SINKS; i++)
        if(sinks[i].used && sinks[i].controller == controller && !memcmp(sinks[i].address, address, 6))
            return &sinks[i];

    return NULL;
}

static void address_text(const uint8_t address[6], char out[18])
{
    dos64k_format(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X", address[0], address[1], address[2], address[3], address[4],
                  address[5]);
}

// ----- The connection

static void release_link(sink *s)
{
    if(s->link) dos64k_bluetooth_release(&client, s->link);

    s->link      = 0;
    s->connected = false;
    s->sdp_cid = s->signal_cid = s->media_cid = s->control_cid = 0;
    s->signal_open = s->control_open = false;
    s->streaming                     = false;
    s->absolute = s->avrcp_pending = s->notified = false;
    s->volume_set                                = 0xFF;
    a2dp_reset(&s->a2dp);
}

static void connect(sink *s, uint64_t now)
{
    dos64_bluetooth_address to = {.type = DOS64_BLUETOOTH_ADDRESS_BREDR};
    uint32_t                link;

    if(s->link) return;

    memcpy(to.address, s->address, 6);

    int status = dos64k_bluetooth_connect(&client, s->controller, &to, &link);

    if(status == -DOS64_E_WOULD_BLOCK)
    {
        // Another connection is being made: the next look.
        s->next_connect = now + HOUSEKEEPING;
        return;
    }

    if(status < 0)
    {
        s->next_connect = now + RECONNECT_MS;
        return;
    }

    s->link         = link;
    s->next_connect = 0;
}

/** Opens what comes next on a connection: SDP to learn what it is, then AVDTP's signalling. */
static void next_channel(sink *s, uint64_t now)
{
    if(!s->connected || s->sdp_cid || s->signal_cid) return;

    if(!s->confirmed)
    {
        static const uint16_t uuids[1]  = {SDP_UUID_AUDIO_SINK};
        static const uint32_t ranges[1] = {0x0000FFFF};

        if(!sdp_query_init(&s->query, s->records, sizeof(s->records), uuids, 1, ranges, 1, 600) ||
           dos64k_bluetooth_open(&client, s->link, SDP_PSM, &s->sdp_cid) < 0)
            s->sdp_cid = 0;

        return;
    }

    if(now < s->signal_after) return;

    if(dos64k_bluetooth_open(&client, s->link, s->avdtp_psm, &s->signal_cid) < 0) s->signal_cid = 0;
}

/** A device that is no A2DP sink: forgotten, its audio device too, until the driver loads again. */
static void not_a_sink(sink *s)
{
    dos64k_log("btaudio: %s has no A2DP sink", s->name);

    if(s->registered) dos64k_audio_unregister(&s->device);

    release_link(s);
    s->registered = false;
    s->probing    = false;
    s->used       = false;
}

static void announce(const sink *s)
{
    char text[18];

    address_text(s->address, text);
    dos64k_log("btaudio: audio device %d, %s (%s)", s->device.index, s->name, text);

    if(loading && !quiet) dos64k_print("BTAUDIO.SYS: audio device %d, %s", s->device.index, s->name);
}

static bool start_playing(dos64_audio_device *device);
static void stop_playing(dos64_audio_device *device);
static void set_volume(dos64_audio_device *device, unsigned control, unsigned left, unsigned right);

/** Registers a sink as an audio device of the mixer. */
static bool register_sink(sink *s)
{
    s->device = (dos64_audio_device){.name       = s->name,
                                     .rate       = A2DP_RATE,
                                     .volumes    = 1u << DOS64_AUDIO_VOLUME_MASTER,
                                     .context    = s,
                                     .start      = start_playing,
                                     .stop       = stop_playing,
                                     .set_volume = set_volume};

    if(dos64k_audio_register(&s->device) < 0)
    {
        dos64k_log("btaudio: no audio device left for %s", s->name);
        return false;
    }

    s->registered = true;
    s->probing    = false;
    announce(s);
    return true;
}

static sink *add_sink(int controller, const dos64_bluetooth_device *device)
{
    for(int i = 0; i < SINKS; i++)
        if(!sinks[i].used)
        {
            sink *s = &sinks[i];

            memset(s, 0, sizeof(*s));
            s->used       = true;
            s->controller = controller;
            s->volume_set = 0xFF;
            s->avdtp_psm  = AVDTP_PSM;
            s->left = s->right = 80;
            s->volume_wanted   = avrcp_volume_of_percent(80);
            memcpy(s->address, device->address, 6);
            memcpy(s->name, device->name, sizeof(s->name));

            if(!s->name[0]) memcpy(s->name, "Bluetooth audio", 16);

            a2dp_init(&s->a2dp, &stream_ops, s, 0);
            return s;
        }

    return NULL;
}

// ----- The mixer's side, which may come with interrupts off: deferred work does the rest

static void apply_play(void *context);
static void apply_volume(void *context);

static bool start_playing(dos64_audio_device *device)
{
    sink *s = device->context;

    s->playing = true;

    if(!s->play_queued) s->play_queued = dos64k_defer(apply_play, s);

    return true;
}

static void stop_playing(dos64_audio_device *device)
{
    sink *s = device->context;

    s->playing = false;

    if(!s->play_queued) s->play_queued = dos64k_defer(apply_play, s);
}

static void set_volume(dos64_audio_device *device, unsigned control, unsigned left, unsigned right)
{
    sink *s = device->context;

    if(control != DOS64_AUDIO_VOLUME_MASTER) return;

    s->left  = left;
    s->right = right;

    if(!s->volume_queued) s->volume_queued = dos64k_defer(apply_volume, s);
}

// ----- AVRCP

static void avrcp_send(sink *s, size_t length, uint8_t pdu, bool command)
{
    if(!s->control_open || !length) return;

    if(command)
    {
        s->avrcp_pending  = true;
        s->pending_label  = s->avrcp_label;
        s->pending_pdu    = pdu;
        s->avrcp_deadline = dos64k_ticks() + AVRCP_WAIT_MS;
    }

    s->avrcp_label = (uint8_t)((s->avrcp_label + 1) & 0x0F);
    dos64k_bluetooth_send(s->link, s->control_cid, s->packet, length);
}

/** Sends the volume wanted, when the device has absolute volume and nothing waits for an answer. */
static void avrcp_next(sink *s)
{
    if(!s->control_open || s->avrcp_pending || !s->absolute) return;

    if(s->volume_wanted != s->volume_set)
    {
        avrcp_send(s, avrcp_set_absolute_volume(s->packet, sizeof(s->packet), s->avrcp_label, s->volume_wanted),
                   AVRCP_SET_ABSOLUTE_VOLUME, true);
        return;
    }

    if(!s->notified)
    {
        s->notified     = true;
        s->notify_label = s->avrcp_label;
        avrcp_send(s, avrcp_register_volume_changed(s->packet, sizeof(s->packet), s->avrcp_label),
                   AVRCP_REGISTER_NOTIFICATION, false);
    }
}

static void avrcp_received(sink *s, const uint8_t *data, size_t length)
{
    avrcp_message m;
    uint8_t       volume;

    // What the device asks of DOS64's target: its PLAY and PAUSE buttons are the headset's button, a key; the rest
    // DOS64 has nothing to give.
    if(length >= 1 && !(data[0] & 2))
    {
        size_t n;

        if(avrcp_button_command(&s->button, data, length, dos64k_ticks(), s->packet, sizeof(s->packet), &n))
            headset_button(s->controller, s->address);

        if(!n) n = avrcp_not_implemented(data, length, s->packet, sizeof(s->packet));

        if(n) dos64k_bluetooth_send(s->link, s->control_cid, s->packet, n);

        return;
    }

    if(!avrcp_parse(data, length, &m) || !m.response) return;

    // The volume changed on the device: MIXER shows it, and it is not sent back.
    if(m.pdu == AVRCP_REGISTER_NOTIFICATION && m.label == s->notify_label)
    {
        if(m.ctype == AVRCP_REJECTED || m.ctype == AVRCP_NOT_IMPLEMENTED) return;

        if(avrcp_volume(&m, &volume))
        {
            unsigned percent = avrcp_percent_of_volume(volume);

            s->volume_set = s->volume_wanted = volume;

            if(percent != (s->left + s->right) / 2)
            {
                s->left = s->right = percent;
                dos64k_audio_volume_changed(&s->device, DOS64_AUDIO_VOLUME_MASTER, percent, percent);
                dos64k_log("btaudio: %s: volume %u from the device", s->name, percent);
            }
        }

        // A notification is had once: asked again after each change (6.7.2).
        if(m.ctype == AVRCP_CHANGED) s->notified = false;

        avrcp_next(s);
        return;
    }

    if(!s->avrcp_pending || m.label != s->pending_label || m.pdu != s->pending_pdu) return;

    s->avrcp_pending = false;

    switch(m.pdu)
    {
        case AVRCP_GET_CAPABILITIES:
            s->absolute = avrcp_supports_volume(&m);
            dos64k_log("btaudio: %s: %s", s->name,
                       s->absolute ? "absolute volume" : "no absolute volume: the samples are scaled");
            break;
        case AVRCP_SET_ABSOLUTE_VOLUME:
            if(avrcp_volume(&m, &volume))
                s->volume_set = volume;
            else
            {
                s->absolute = false;
                dos64k_log("btaudio: %s refused absolute volume: the samples are scaled", s->name);
            }

            break;
        default:
            break;
    }

    avrcp_next(s);
}

static void apply_volume(void *context)
{
    sink *s = context;

    s->volume_queued = false;
    s->volume_wanted = avrcp_volume_of_percent((s->left + s->right) / 2);
    avrcp_next(s);
}

// ----- Streaming

/** A media packet's frames: the mixer's, scaled when the device has no absolute volume. */
static void fill(sink *s, unsigned frames)
{
    dos64k_audio_fill(&s->device, s->pcm, frames);

    if(s->absolute) return;

    uint32_t left = s->left * s->left * 65536u / 10000u, right = s->right * s->right * 65536u / 10000u;

    if(left == 65536 && right == 65536) return;

    for(unsigned f = 0; f < frames; f++)
    {
        s->pcm[2 * f]     = (int16_t)(s->pcm[2 * f] * (int32_t)left >> 16);
        s->pcm[2 * f + 1] = (int16_t)(s->pcm[2 * f + 1] * (int32_t)right >> 16);
    }
}

/** Encodes a media packet's frames and sends it, unless the controller's queue holds too many already. */
static void send_media(sink *s)
{
    unsigned samples = sbc_frame_samples(&s->encoder.config);
    unsigned count   = s->frames_per_packet;

    for(unsigned i = 0; i < count; i++)
        sbc_encode(&s->encoder, s->pcm + 2 * i * samples, s->frames + i * s->frame_length, s->frame_length);

    int queued = dos64k_bluetooth_queued(s->link);

    if(queued < 0 || queued >= BACKLOG)
    {
        // Dropped: the sink hears a gap of its time, as the timestamp says.
        s->media.timestamp += count * samples;
        s->dropped_busy++;
        return;
    }

    size_t length = avdtp_media_packet(&s->media, s->frames, s->frame_length, count, samples, s->media_mtu, s->packet,
                                       sizeof(s->packet));

    if(dos64k_bluetooth_send(s->link, s->media_cid, s->packet, length) < 0)
        s->dropped_busy++;
    else
        s->sent++;
}

static void pump(void *unused)
{
    uint64_t now  = dos64k_ticks();
    bool     some = false;

    (void)unused;

    for(int i = 0; i < SINKS; i++)
    {
        sink    *s = &sinks[i];
        unsigned drop;

        if(!s->used || !s->registered || !s->playing) continue;

        some = true;

        unsigned packets = pace_due(&s->pace, now, 8, &drop);
        bool     send    = s->streaming && s->media_cid && s->frames_per_packet && !s->held;

        // What is late, and everything while nothing streams, is read and dropped: the mixer keeps its pace.
        for(unsigned d = 0; d < drop + (send ? 0 : packets); d++)
        {
            fill(s, s->pace.unit);

            if(send) s->media.timestamp += s->pace.unit;
        }

        for(unsigned p = 0; send && p < packets; p++)
        {
            fill(s, s->pace.unit);
            send_media(s);
        }
    }

    if(!some && pump_timer >= 0)
    {
        dos64k_timer_remove(pump_timer);
        pump_timer = -1;
    }
}

/** The frames a media packet carries: whole SBC frames once streaming, else as many as a typical packet's. */
static uint32_t unit_of(const sink *s)
{ return s->frames_per_packet ? s->frames_per_packet * sbc_frame_samples(&s->a2dp.config) : 7 * 128; }

static void apply_play(void *context)
{
    sink    *s   = context;
    uint64_t now = dos64k_ticks();

    s->play_queued = false;

    if(s->playing)
    {
        pace_start(&s->pace, A2DP_RATE, unit_of(s), LEAD_MS, BEHIND_MS, now);

        if(pump_timer < 0) pump_timer = dos64k_timer_add(PUMP_MS, pump, NULL);

        if(!s->link)
            connect(s, now);
        else if(s->signal_open)
            a2dp_want_streaming(&s->a2dp, !s->held, now);
    }
    else if(s->signal_open)
        a2dp_want_streaming(&s->a2dp, false, now);
}

/** The stream started: the encoder set up from its configuration, the pace started again with its lead. */
static void begin_streaming(sink *s)
{
    uint8_t random[10];

    s->frame_length      = sbc_frame_length(&s->a2dp.config);
    s->frames_per_packet = avdtp_media_frames(s->frame_length, s->media_mtu);

    if(!s->frames_per_packet || !sbc_encoder_init(&s->encoder, &s->a2dp.config))
    {
        dos64k_log("btaudio: %s: frames of %u bytes do not fit its MTU of %u", s->name, (unsigned)s->frame_length,
                   s->media_mtu);
        a2dp_want_open(&s->a2dp, false, dos64k_ticks());
        return;
    }

    // RTP's sequence and timestamp start at random (RFC 3550, 5.1).
    dos64k_random(random, sizeof(random));
    avdtp_media_init(&s->media, (uint16_t)(random[0] | random[1] << 8),
                     (uint32_t)(random[2] | random[3] << 8 | random[4] << 16 | (uint32_t)random[5] << 24),
                     (uint32_t)(random[6] | random[7] << 8 | random[8] << 16 | (uint32_t)random[9] << 24));
    s->streaming    = true;
    s->sent         = 0;
    s->dropped_busy = 0;
    pace_start(&s->pace, A2DP_RATE, unit_of(s), LEAD_MS, BEHIND_MS, dos64k_ticks());
    dos64k_log("btaudio: %s: streaming SBC, bitpool %u, %u bytes a frame, %u frames a packet, %u kbit/s", s->name,
               s->a2dp.config.bitpool, (unsigned)s->frame_length, s->frames_per_packet,
               sbc_bit_rate(&s->a2dp.config) / 1000);
}

static void end_streaming(sink *s, const char *why)
{
    if(!s->streaming) return;

    s->streaming = false;
    dos64k_log("btaudio: %s: %s after %u packets, %u dropped as the radio was busy, %u ms dropped as late", s->name,
               why, s->sent, s->dropped_busy, (unsigned)(s->pace.dropped * 1000 / A2DP_RATE));
}

// ----- AVDTP's stream

static void sink_send_signal(void *context, const uint8_t *packet, size_t length)
{
    sink *s = context;

    if(s->signal_open) dos64k_bluetooth_send(s->link, s->signal_cid, packet, length);
}

static void sink_event(void *context, int event)
{
    sink *s = context;

    switch(event)
    {
        case A2DP_EVENT_OPEN_MEDIA:
            if(dos64k_bluetooth_open(&client, s->link, s->avdtp_psm, &s->media_cid) < 0)
            {
                s->media_cid = 0;
                a2dp_media(&s->a2dp, false, dos64k_ticks());
            }

            break;
        case A2DP_EVENT_READY:
            dos64k_log("btaudio: %s: stream open, SBC at 48 kHz, bitpool %u, %u subbands, %u blocks, mode %u", s->name,
                       s->a2dp.config.bitpool, s->a2dp.config.subbands, s->a2dp.config.blocks, s->a2dp.config.mode);
            break;
        case A2DP_EVENT_STREAMING:
            begin_streaming(s);
            break;
        case A2DP_EVENT_SUSPENDED:
            end_streaming(s, "suspended");
            break;
        case A2DP_EVENT_CLOSED:
            end_streaming(s, "closed");

            if(s->media_cid) dos64k_bluetooth_close(s->link, s->media_cid);

            s->media_cid         = 0;
            s->frames_per_packet = 0;
            break;
        case A2DP_EVENT_FAILED:
            dos64k_log("btaudio: %s: the stream could not be set up (AVDTP error %02x)", s->name, s->a2dp.error);
            break;
        default:
            break;
    }
}

// ----- The Bluetooth layer's callbacks

static void bt_connected(void *context, uint32_t link, int status)
{
    sink *s = by_link(link);

    (void)context;

    if(leaudio_connected(link, status)) return;

    if(!s) return;

    if(status)
    {
        dos64k_log("btaudio: %s could not be connected (error %02x)", s->name, status & 0xFF);
        s->link         = 0;
        s->next_connect = s->playing ? dos64k_ticks() + RECONNECT_MS : 0;

        if(s->probing) s->used = false;

        return;
    }

    dos64_bluetooth_link info;

    s->connected    = true;
    s->signal_after = dos64k_bluetooth_link_info(link, &info) && info.incoming ? dos64k_ticks() + 1500 : 0;
    dos64k_log("btaudio: %s connected", s->name);
    next_channel(s, dos64k_ticks());
    headset_link_up(s->controller, s->address, s->name, link);
}

/** Whether a paired device's kind may be an A2DP sink worth asking: not the input devices, which HID drives. */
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
        case DOS64_BLUETOOTH_KIND_WATCH:
        case DOS64_BLUETOOTH_KIND_TAG:
        case DOS64_BLUETOOTH_KIND_HEALTH:
            return false;
        default:
            return true;
    }
}

static bool audio_kind(uint8_t kind)
{ return kind == DOS64_BLUETOOTH_KIND_HEADSET || kind == DOS64_BLUETOOTH_KIND_SPEAKER; }

/** The paired device at an address, from the list read last: NULL when it is not paired. */
static const dos64_bluetooth_paired *paired_of(int count, int controller, const uint8_t address[6])
{
    for(int i = 0; i < count; i++)
        if(paired[i].controller == controller && !memcmp(paired[i].device.address, address, 6)) return &paired[i];

    return NULL;
}

static void bt_link(void *context, uint32_t link, bool up, uint8_t reason)
{
    (void)context;

    leaudio_link(link, up, reason);

    if(!up)
    {
        sink *s = by_link(link);

        headset_link_down(link);

        if(!s) return;

        dos64k_log("btaudio: %s disconnected (reason %02x)", s->name, reason);
        end_streaming(s, "lost");
        s->link = 0;  // Gone: nothing to let go.
        release_link(s);
        s->next_connect = s->playing ? dos64k_ticks() + RECONNECT_MS : 0;

        if(s->probing) s->used = false;

        return;
    }

    dos64_bluetooth_link info;

    if(by_link(link) || !dos64k_bluetooth_link_info(link, &info) || info.type != DOS64_BLUETOOTH_ADDRESS_BREDR) return;

    sink *s = by_address(info.controller, info.address);

    if(!s)
    {
        // A paired device that may play sound, connected by someone else: asked by SDP.
        int                           count = dos64k_bluetooth_paired(paired, PAIRED_MAX);
        const dos64_bluetooth_paired *p =
            paired_of(count > PAIRED_MAX ? PAIRED_MAX : count, info.controller, info.address);

        if(!p || !may_play(p->device.kind) || !(s = add_sink(info.controller, &p->device))) return;

        s->probing = true;
    }

    if(s->link) return;

    connect(s, dos64k_ticks());
}

/** A channel the device opened to AVDTP's PSM: signalling first, then the media channel. */
static bool incoming_avdtp(sink *s, uint16_t cid)
{
    if(!s->signal_open)
    {
        // DOS64's own, if it is being opened, closes when it opens (bt_opened finds it no one's).
        s->signal_cid = cid;
        return true;
    }

    if(s->a2dp.state == A2DP_MEDIA && !s->media_cid)
    {
        s->media_cid = cid;
        return true;
    }

    return false;
}

static void bt_opened(void *context, uint32_t link, uint16_t cid, uint16_t psm, uint16_t mtu)
{
    sink    *s   = by_link(link);
    uint64_t now = dos64k_ticks();
    uint8_t  request[64];

    (void)context;

    if(headset_opened(link, cid)) return;

    if(!s && (psm == AVDTP_PSM || psm == AVRCP_PSM))
    {
        // A device that called DOS64 and opens its channels: held, if it is one of the sinks.
        dos64_bluetooth_link info;

        if(dos64k_bluetooth_link_info(link, &info) && (s = by_address(info.controller, info.address)) && !s->link)
            connect(s, now);

        if(s && s->link != link) s = NULL;
    }

    if(!s)
    {
        dos64k_bluetooth_close(link, cid);
        return;
    }

    if(cid == s->sdp_cid)
    {
        size_t n = sdp_query_request(&s->query, request, sizeof(request));

        if(n) dos64k_bluetooth_send(link, cid, request, n);

        return;
    }

    if(psm == AVRCP_PSM && (cid == s->control_cid || !s->control_open))
    {
        s->control_cid  = cid;
        s->control_open = true;
        s->control_mtu  = mtu;
        s->notified     = false;
        avrcp_send(s, avrcp_get_events(s->packet, sizeof(s->packet), s->avrcp_label), AVRCP_GET_CAPABILITIES, true);
        return;
    }

    if(psm == s->avdtp_psm && cid != s->signal_cid && cid != s->media_cid && !incoming_avdtp(s, cid))
    {
        dos64k_bluetooth_close(link, cid);
        return;
    }

    if(cid == s->signal_cid && !s->signal_open)
    {
        s->signal_open = true;
        a2dp_init(&s->a2dp, &stream_ops, s, s->avdtp_version);
        a2dp_opened(&s->a2dp, mtu, now);
        a2dp_want_open(&s->a2dp, true, now);

        if(s->playing && !s->held) a2dp_want_streaming(&s->a2dp, true, now);

        // AVRCP's control channel, for the volume.
        if(!s->control_cid && dos64k_bluetooth_open(&client, link, AVRCP_PSM, &s->control_cid) < 0) s->control_cid = 0;

        return;
    }

    if(cid == s->media_cid)
    {
        s->media_mtu = mtu > PACKET_MAX ? PACKET_MAX : mtu;
        a2dp_media(&s->a2dp, true, now);
        return;
    }

    dos64k_bluetooth_close(link, cid);
}

static void bt_closed(void *context, uint32_t link, uint16_t cid, int reason)
{
    sink    *s   = by_link(link);
    uint64_t now = dos64k_ticks();

    (void)context;

    if(headset_closed(link, cid)) return;

    if(!s || !cid) return;

    if(cid == s->sdp_cid)
    {
        s->sdp_cid = 0;

        // A query that did not end: a headset or speaker is taken as a sink still, AVDTP's PSM the usual one.
        if(!s->confirmed && s->probing)
        {
            not_a_sink(s);
            return;
        }

        if(!s->confirmed) dos64k_log("btaudio: %s: SDP gave no answer (%d): trying AVDTP", s->name, reason);

        s->confirmed = true;
        next_channel(s, now);
    }
    else if(cid == s->signal_cid)
    {
        end_streaming(s, "closed");
        s->signal_cid  = 0;
        s->signal_open = false;

        // Opened again a while later, while connected: not each second when the device refuses it.
        s->signal_after = now + RECONNECT_MS * 2;
        a2dp_reset(&s->a2dp);

        if(s->media_cid) dos64k_bluetooth_close(link, s->media_cid);

        s->media_cid = 0;
    }
    else if(cid == s->media_cid)
    {
        end_streaming(s, "closed");
        s->media_cid         = 0;
        s->frames_per_packet = 0;
        a2dp_media(&s->a2dp, false, now);
    }
    else if(cid == s->control_cid)
    {
        s->control_cid  = 0;
        s->control_open = false;
        s->absolute     = false;
    }
}

static void sdp_answered(sink *s, const uint8_t *data, size_t length)
{
    uint8_t       request[64];
    int           result = sdp_query_response(&s->query, data, length);
    sdp_element   lists;
    sdp_a2dp_info info;

    if(result == SDP_QUERY_MORE)
    {
        size_t n = sdp_query_request(&s->query, request, sizeof(request));

        if(n) dos64k_bluetooth_send(s->link, s->sdp_cid, request, n);

        return;
    }

    uint16_t cid = s->sdp_cid;

    s->sdp_cid = 0;
    dos64k_bluetooth_close(s->link, cid);

    if(result != SDP_QUERY_DONE || !sdp_query_result(&s->query, &lists) || !sdp_a2dp_sink_record(&lists, &info))
    {
        not_a_sink(s);
        return;
    }

    s->confirmed     = true;
    s->avdtp_psm     = info.psm ? info.psm : AVDTP_PSM;
    s->avdtp_version = info.avdtp_version;
    dos64k_log("btaudio: %s: A2DP sink, AVDTP %u.%u, A2DP %u.%u, features %04x", s->name, info.avdtp_version >> 8,
               info.avdtp_version & 0xFF, info.a2dp_version >> 8, info.a2dp_version & 0xFF, info.features);

    if(s->probing && !register_sink(s))
    {
        release_link(s);
        s->used = false;
        return;
    }

    next_channel(s, dos64k_ticks());
}

static void bt_received(void *context, uint32_t link, uint16_t cid, const uint8_t *data, size_t length)
{
    sink *s = by_link(link);

    (void)context;

    if(headset_received(link, cid, data, length)) return;

    if(!s) return;

    if(cid == s->sdp_cid)
        sdp_answered(s, data, length);
    else if(cid == s->signal_cid && s->signal_open)
        a2dp_receive(&s->a2dp, data, length, dos64k_ticks());
    else if(cid == s->control_cid && s->control_open)
        avrcp_received(s, data, length);
}

void btaudio_hold(int controller, const uint8_t address[6], bool hold)
{
    sink *s = by_address(controller, address);

    if(!s || s->held == hold) return;

    s->held = hold;
    dos64k_log("btaudio: %s: A2DP %s", s->name, hold ? "held suspended for the headset profile" : "let go");

    if(s->signal_open) a2dp_want_streaming(&s->a2dp, s->playing && !hold, dos64k_ticks());
}

// ----- Housekeeping

/** The paired devices read again: headphones and speakers paired since are registered, those forgotten let go. */
static void look_at_paired(uint64_t now)
{
    int  count       = dos64k_bluetooth_paired(paired, PAIRED_MAX);
    bool seen[SINKS] = {false};

    if(count < 0) return;

    if(count > PAIRED_MAX) count = PAIRED_MAX;

    for(int i = 0; i < count; i++)
    {
        const dos64_bluetooth_device *d = &paired[i].device;
        sink                         *s = by_address(paired[i].controller, d->address);

        if(s)
        {
            seen[s - sinks] = true;
            continue;
        }

        // Over BR/EDR, which A2DP needs; headphones, headsets and speakers, which their class of device tells.
        if(!audio_kind(d->kind) ||
           (d->flags & (DOS64_BLUETOOTH_DEVICE_LE | DOS64_BLUETOOTH_DEVICE_BREDR)) == DOS64_BLUETOOTH_DEVICE_LE)
            continue;

        if(!(s = add_sink(paired[i].controller, d))) break;

        seen[s - sinks] = true;

        if(!register_sink(s))
        {
            s->used = false;
            continue;
        }

        // Called now, so that the stream is ready when something plays.
        connect(s, now);
    }

    for(int i = 0; i < SINKS; i++)
        if(sinks[i].used && !sinks[i].probing && !seen[i])
        {
            dos64k_log("btaudio: %s is no longer paired", sinks[i].name);
            headset_forget(sinks[i].controller, sinks[i].address);

            if(sinks[i].registered) dos64k_audio_unregister(&sinks[i].device);

            release_link(&sinks[i]);
            sinks[i].used = false;
        }
}

static void housekeeping(void *unused)
{
    uint64_t now = dos64k_ticks();

    (void)unused;

    look_at_paired(now);
    leaudio_housekeeping(now);

    for(int i = 0; i < SINKS; i++)
    {
        sink *s = &sinks[i];

        if(!s->used) continue;

        a2dp_tick(&s->a2dp, now);

        if(s->avrcp_pending && now >= s->avrcp_deadline)
        {
            s->avrcp_pending = false;
            avrcp_next(s);
        }

        if(s->connected) next_channel(s, now);

        if(!s->link && s->next_connect && now >= s->next_connect) connect(s, now);
    }
}

/**
 * Bluetooth controllers, for INSTALLHW and CONFIGURE (D175): the driver is offered where headphones can be paired. The
 * kernel's own transport takes the controllers; the driver never sees them.
 */
static const dos64_usb_class_match controllers[] = {
    {0xE0, 0x01, 0x01, 0}
};

DOS64_DRIVER_HWIDS(DOS64_HWIDS_USB_CLASS, controllers);

int DriverEntry(const dos64_driver_info *info)
{
    if(info->abi < 16)
    {
        dos64k_print("BTAUDIO.SYS: needs a DOS64 kernel of driver ABI 16 or later; this one is of ABI %u", info->abi);
        return -DOS64_E_NOT_SUPPORTED;
    }

    // A command line it does not take: it does not load, and says nothing, as the kernel tells the user (D279).
    const drvargs_switch switches[] = {
        { "Q", &quiet},
        {NULL,   NULL}
    };

    if(!drvargs_switches(info->arguments, switches)) return -DOS64_E_INVALID_PARAMETER;

    client = (dos64_bluetooth_client){.size      = sizeof(client),
                                      .connected = bt_connected,
                                      .link      = bt_link,
                                      .opened    = bt_opened,
                                      .closed    = bt_closed,
                                      .received  = bt_received};

    int r = dos64k_bluetooth_register(&client);

    if(r < 0) return r;

    // The channels a sink opens to its source: AVDTP's, and AVRCP's control channel.
    if(dos64k_bluetooth_listen(&client, AVDTP_PSM) < 0 || dos64k_bluetooth_listen(&client, AVRCP_PSM) < 0)
        dos64k_log("btaudio: another driver takes AVDTP's or AVCTP's channels: devices that call are not taken");

    // The headsets' voice, through the Headset profile (D383).
    if((r = headset_init(&client)) < 0) dos64k_log("btaudio: no headset profile (error %d)", -r);

    if(dos64k_timer_add(HOUSEKEEPING, housekeeping, NULL) < 0)
    {
        dos64k_bluetooth_unregister(&client);
        return -DOS64_E_NOT_READY;
    }

    look_at_paired(dos64k_ticks());
    leaudio_init(&client, quiet);

    bool any = leaudio_any();

    for(int i = 0; i < SINKS; i++) any |= sinks[i].registered;

    if(!any && !quiet) dos64k_print("BTAUDIO.SYS: waiting for paired Bluetooth headphones and speakers");

    loading = false;
    return 0;
}