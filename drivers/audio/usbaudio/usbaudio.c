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
 * @file usbaudio.c
 * @brief USBAUDIO.SYS: USB Audio Class 1 and 2 devices as DOS64 audio devices (D348).
 *
 *     DEVICE=C:\DOS64\USBAUDIO.SYS [/Q]
 *
 * A loadable USB driver (D138) that takes each audio function's control interface and its streaming interfaces, as
 * devices are plugged in and from those already there. Each function is an audio device of the kernel's mixer (D163):
 * it plays through the streaming interface whose endpoint goes out and records through the one whose endpoint comes
 * in, each in the alternate setting uac.c chose, selected and set to its rate as the device comes; when the two take
 * no rate in common, recording is a device of its own. Its isochronous streams (D347) start and stop with the mixer's
 * streams: each packet that goes out is filled from the mixer, as many frames as the rate gives the packet's share of
 * time, or as an asynchronous endpoint's feedback asks; each one that comes in is handed to it. The master volume is
 * the playing path's feature unit, and recording's, a microphone's or a line's, its own; they are set by deferred work,
 * as the mixer may set them with interrupts off. /Q leaves out the announcements.
 */

#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <drvargs/drvargs.h>
#include <stdint.h>
#include <string.h>

#include "uac.h"

#define CARDS      4   ///< As many as the kernel has audio devices.
#define BUFFERED   32  ///< Milliseconds of packets queued ahead.
#define TIMEOUT_MS 1000

// Requests.
#define REQ_SET_INTERFACE  0x0B
#define REQ_GET_DESCRIPTOR 0x06
#define REQ_CUR            0x01  ///< UAC 1's SET_CUR, and UAC 2's CUR, with the direction saying which.
#define REQ_RANGE          0x02  ///< UAC 2.
#define REQ_GET_MIN        0x82  ///< UAC 1.
#define REQ_GET_MAX        0x83
#define REQ_GET_RES        0x84

#define TYPE_TO_INTERFACE 0x01
#define TYPE_CLASS_SET_IF 0x21
#define TYPE_CLASS_SET_EP 0x22
#define TYPE_CLASS_GET_IF 0xA1
#define TYPE_STANDARD_IN  0x80

#define CS_MUTE     0x01
#define CS_VOLUME   0x02
#define CS_AGC      0x07
#define CS_RATE     0x01  ///< UAC 1's endpoint's sampling frequency, UAC 2's clock's.
#define CS_SELECTOR 0x01  ///< UAC 2's clock selector's input.

typedef struct card card;

/** A direction of a card: its setting, its stream and its volume. */
typedef struct
{
    card                *card;
    const uac_direction *direction;
    bool                 in;
    uint32_t             rate;
    uint32_t             microframes;  ///< Between packets.
    uint32_t             step;         ///< Frames a packet, 16.16, from the rate.
    volatile uint32_t    feedback;     ///< Frames a packet, 16.16, as the feedback endpoint asks; 0 until it does.
    uint32_t             fraction;     ///< What the packets so far left of a frame, 16.16.
    uint16_t             packets;
    uint32_t             packet_size;
    uint32_t             most_frames;  ///< A packet's at most.
    int16_t             *frames;       ///< A packet's in the kernel's format.
    dos64_audio_device  *device;       ///< The kernel's device it plays or records on.
    int16_t              volume_min, volume_max, volume_res;
    uint8_t              volume_channel;  ///< The channel whose volume was read: 0 the master.
    volatile unsigned    left, right;     ///< The volume to set, 0 to 100.
    bool                 gap;             ///< Recording: started, or a packet was lost or empty, since the last.
} direction;

struct card
{
    dos64_usb_device  *usb;
    bool               high_speed;
    uac_function       function;
    direction          play, record;
    dos64_audio_device device;
    dos64_audio_device record_device;  ///< Recording, when it has a rate of its own.
    bool               record_apart;
    bool               registered, record_registered;
    volatile bool      volumes_queued;
    char               name[48], record_name[56];
};

static card cards[CARDS];
static bool quiet;

// ----- Requests

static int control(const card *c, uint8_t type, uint8_t request, uint16_t value, uint16_t index, void *data,
                   uint16_t length)
{ return dos64k_usb_control(c->usb, type, request, value, index, data, length); }

/** The device's product name, in ASCII, into @p out; "USB audio" when it has none. */
static void product_name(card *c, char *out, size_t size)
{
    static const char fallback[] = "USB audio";
    uint8_t           descriptor[255];

    memcpy(out, fallback, sizeof(fallback));

    if(control(c, TYPE_STANDARD_IN, REQ_GET_DESCRIPTOR, 0x0100, 0, descriptor, 18) < 18 || !descriptor[15]) return;

    int got = control(c, TYPE_STANDARD_IN, REQ_GET_DESCRIPTOR, (uint16_t)(0x0300 | descriptor[15]), 0x0409, descriptor,
                      sizeof(descriptor));

    if(got < 4) return;

    size_t n = 0;

    for(int i = 2; i + 1 < got && i + 1 < descriptor[0] && n + 1 < size; i += 2)
        out[n++] = descriptor[i + 1] || descriptor[i] < 0x20 || descriptor[i] > 0x7E ? '?' : (char)descriptor[i];

    out[n] = 0;

    while(n && out[n - 1] == ' ') out[--n] = 0;

    if(!n) memcpy(out, fallback, sizeof(fallback));
}

// ----- Streams

/** A packet going out ended, or is to be filled first: the next one, from the mixer. */
static void play_packet(void *context, dos64_usb_iso_packet *packet)
{
    direction         *d       = context;
    const uac_setting *setting = &d->direction->setting;
    uint32_t           step    = d->feedback ? d->feedback : d->step;

    d->fraction += step;

    uint32_t frames = d->fraction >> 16;

    d->fraction &= 0xFFFF;

    if(frames > d->most_frames) frames = d->most_frames;

    if(frames) dos64k_audio_fill(d->device, d->frames, frames);

    uac_to_device(setting, d->frames, packet->data, frames);
    packet->length = frames * uac_frame_bytes(setting);
}

/**
 * A packet came in: its frames, to the mixer's recording streams. Some devices begin what they send after a pause in
 * the host's polling, as the stream starts or after a packet lost or empty, with a frame of nonsense (a Generalplus
 * headset's is near full scale, a click): that first frame is left out.
 */
static void record_packet(void *context, dos64_usb_iso_packet *packet)
{
    direction         *d       = context;
    const uac_setting *setting = &d->direction->setting;

    if(packet->status == DOS64_USB_ISO_FRESH) return;

    if(packet->status != DOS64_USB_ISO_OK || !packet->length)
    {
        d->gap = true;
        return;
    }

    uint32_t bytes = uac_frame_bytes(setting), frames = packet->length / bytes, skip = d->gap && frames > 1;

    d->gap = false;

    if(frames - skip > d->most_frames) frames = d->most_frames + skip;

    uac_from_device(setting, packet->data + skip * bytes, d->frames, frames - skip);
    dos64k_audio_captured(d->device, d->frames, frames - skip);
}

/** An asynchronous endpoint's feedback came: the frames each packet is to carry. */
static void feedback_packet(void *context, dos64_usb_iso_packet *packet)
{
    direction *d = context;

    if(packet->status != DOS64_USB_ISO_OK) return;

    uint32_t step = uac_feedback_step(packet->data, packet->length, d->card->high_speed, d->microframes, d->step);

    if(step) d->feedback = step;
}

/** Starts a direction's streams, with interrupts off: never waits. */
static bool start_direction(direction *d)
{
    const uac_setting *s = &d->direction->setting;

    d->fraction = 0;
    d->gap      = true;

    if(!dos64k_usb_iso_start(d->card->usb, s->endpoint, d->packets, d->packet_size, d->in ? record_packet : play_packet,
                             d))
        return false;

    // The feedback endpoint's packets, as many and as often as its interval gives them.
    if(s->feedback &&
       !dos64k_usb_iso_start(d->card->usb, s->feedback, 8, s->feedback_max_packet & 0x7FF, feedback_packet, d))
        d->feedback = 0;

    return true;
}

static void stop_direction(direction *d)
{
    const uac_setting *s = &d->direction->setting;

    dos64k_usb_iso_stop(d->card->usb, s->endpoint);

    if(s->feedback) dos64k_usb_iso_stop(d->card->usb, s->feedback);
}

static bool start(dos64_audio_device *device)
{
    card *c = device->context;

    return c->usb && c->function.play.present && device == &c->device && start_direction(&c->play);
}

static void stop(dos64_audio_device *device)
{
    card *c = device->context;

    if(c->usb && c->function.play.present && device == &c->device) stop_direction(&c->play);
}

static bool start_input(dos64_audio_device *device)
{
    card *c = device->context;

    return c->usb && c->function.record.present && start_direction(&c->record);
}

static void stop_input(dos64_audio_device *device)
{
    card *c = device->context;

    if(c->usb && c->function.record.present) stop_direction(&c->record);
}

// ----- Volumes

/** Sets a feature unit's control @p selector of channel @p channel to @p value, of @p size bytes. */
static void set_control(card *c, uint8_t unit, uint8_t selector, uint8_t channel, int16_t value, uint16_t size)
{
    uint8_t data[2] = {(uint8_t)value, (uint8_t)((uint16_t)value >> 8)};

    control(c, TYPE_CLASS_SET_IF, REQ_CUR, (uint16_t)(selector << 8 | channel),
            (uint16_t)(unit << 8 | c->function.control), data, size);
}

/** A volume of 0 to 100 as the direction's feature unit's, in 1/256 dB: a recording's is its gain. */
static int16_t decibels(const direction *d, unsigned volume)
{ return uac_volume(volume, d->volume_min, d->volume_max, d->volume_res, d->in); }

/**
 * Sets a direction's feature unit to its volume: each channel's own volume when it has them (left the first, right
 * the second and the rest, a single channel their mean), else the master's at their mean; and mute when both are 0,
 * the master's or each channel's.
 */
static void apply_volume(card *c, direction *d)
{
    const uac_feature *f    = &d->direction->feature;
    unsigned           left = d->left, right = d->right, mean = (left + right) / 2;
    unsigned           channels = d->direction->setting.channels;

    if(!f->unit) return;

    for(unsigned ch = 1; ch <= channels && ch < UAC_FEATURES; ch++)
    {
        unsigned v = channels == 1 ? mean : ch == 1 ? left : right;

        if(f->volume[ch]) set_control(c, f->unit, CS_VOLUME, (uint8_t)ch, decibels(d, v), 2);

        if(f->mute[ch] && !f->mute[0]) set_control(c, f->unit, CS_MUTE, (uint8_t)ch, v == 0, 1);
    }

    if(f->volume[0] && !f->volume[1]) set_control(c, f->unit, CS_VOLUME, 0, decibels(d, mean), 2);

    if(f->mute[0]) set_control(c, f->unit, CS_MUTE, 0, left == 0 && right == 0, 1);
}

/** Deferred work: the volumes the mixer set, to the device. */
static void apply_volumes(void *context)
{
    card *c = context;

    c->volumes_queued = false;

    if(!c->usb) return;

    if(c->function.play.present) apply_volume(c, &c->play);
    if(c->function.record.present) apply_volume(c, &c->record);
}

static void set_volume(dos64_audio_device *device, unsigned volume, unsigned left, unsigned right)
{
    card      *c = device->context;
    direction *d = volume == DOS64_AUDIO_VOLUME_MASTER ? &c->play : &c->record;

    d->left  = left;
    d->right = right;

    if(!c->volumes_queued) c->volumes_queued = dos64k_defer(apply_volumes, c);
}

/**
 * Reads the range of a direction's volume, from the master's control or its first channel's, and its steps; and turns
 * its automatic gain off, which would undo the volume.
 */
static void read_volume_range(card *c, direction *d)
{
    const uac_feature *f = &d->direction->feature;
    uint8_t            data[64];

    d->volume_min = -48 * 256;
    d->volume_max = 0;
    d->volume_res = 1;

    for(unsigned ch = 0; ch < UAC_FEATURES && f->unit; ch++)
        if(f->agc[ch]) set_control(c, f->unit, CS_AGC, (uint8_t)ch, 0, 1);

    for(unsigned ch = 0; ch < UAC_FEATURES && f->unit; ch++)
    {
        if(!f->volume[ch]) continue;

        uint16_t value = (uint16_t)(CS_VOLUME << 8 | ch), index = (uint16_t)(f->unit << 8 | c->function.control);

        d->volume_channel = (uint8_t)ch;

        if(c->function.version == 2)
        {
            int got = control(c, TYPE_CLASS_GET_IF, REQ_RANGE, value, index, data, sizeof(data));

            uac_range16(data, got > 0 ? (size_t)got : 0, &d->volume_min, &d->volume_max, &d->volume_res);
        }
        else if(control(c, TYPE_CLASS_GET_IF, REQ_GET_MIN, value, index, data, 2) == 2 &&
                control(c, TYPE_CLASS_GET_IF, REQ_GET_MAX, value, index, data + 2, 2) == 2)
        {
            d->volume_min = (int16_t)(data[0] | data[1] << 8);
            d->volume_max = (int16_t)(data[2] | data[3] << 8);

            if(control(c, TYPE_CLASS_GET_IF, REQ_GET_RES, value, index, data + 4, 2) == 2)
                d->volume_res = (int16_t)(data[4] | data[5] << 8);
        }

        if(d->volume_res <= 0) d->volume_res = 1;

        if(d->volume_min > d->volume_max) d->volume_min = d->volume_max;

        return;
    }
}

// ----- Devices

/**
 * Selects a direction's alternate setting, sets its rate, and makes its endpoints usable; its packets: as many as
 * BUFFERED milliseconds take, a multiple of 8, and the frames they carry at most. False when the device refuses.
 */
static bool setup_direction(card *c, direction *d, const uac_direction *dir, bool in, uint32_t rate)
{
    const uac_setting *s = &dir->setting;

    d->card      = c;
    d->direction = dir;
    d->in        = in;
    d->rate      = rate;

    if(control(c, TYPE_TO_INTERFACE, REQ_SET_INTERFACE, s->alternate, s->interface, NULL, 0) < 0) return false;

    uint8_t data[4] = {(uint8_t)rate, (uint8_t)(rate >> 8), (uint8_t)(rate >> 16), (uint8_t)(rate >> 24)};

    // A clock selector takes the input the clock was found through, which need not be the one it has: some devices
    // keep what the last system chose, another clock at another rate, and play too fast or too slow for the stream.
    if(c->function.version == 2 && dir->selector)
    {
        uint8_t input = 1;

        control(c, TYPE_CLASS_SET_IF, REQ_CUR, CS_SELECTOR << 8, (uint16_t)(dir->selector << 8 | c->function.control),
                &input, 1);
    }

    // UAC 1: the endpoint's rate, when it has several or says it can be set; UAC 2: the clock's.
    if(c->function.version == 2 && dir->clock)
        control(c, TYPE_CLASS_SET_IF, REQ_CUR, CS_RATE << 8, (uint16_t)(dir->clock << 8 | c->function.control), data,
                4);
    else if(c->function.version == 1 && (s->rate_control || s->continuous || s->rate_count > 1))
        control(c, TYPE_CLASS_SET_EP, REQ_CUR, CS_RATE << 8, s->endpoint, data, 3);

    dos64_usb_endpoint endpoint = {s->endpoint, 1, s->max_packet, s->interval};

    if(!dos64k_usb_configure_endpoint(c->usb, &endpoint)) return false;

    if(s->feedback)
    {
        dos64_usb_endpoint feedback = {s->feedback, 1, s->feedback_max_packet, s->feedback_interval};

        if(!dos64k_usb_configure_endpoint(c->usb, &feedback)) return false;
    }

    uint32_t exponent = s->interval ? s->interval - 1u : 0;

    d->microframes = c->high_speed ? 1u << (exponent > 3 ? 3 : exponent) : 8u << (exponent > 4 ? 4 : exponent);
    d->step        = uac_step(rate, d->microframes);
    d->packet_size = (uint32_t)(s->max_packet & 0x7FF) * (1u + (s->max_packet >> 11 & 3));
    d->most_frames = d->packet_size / uac_frame_bytes(s);

    uint32_t packets = BUFFERED * 8 / d->microframes;

    packets    = packets < 8 ? 8 : packets > 128 ? 128 : (packets + 7) / 8 * 8;
    d->packets = (uint16_t)packets;
    d->frames  = dos64k_alloc(d->most_frames * 2 * sizeof(int16_t));
    return d->frames != NULL;
}

/** Undoes what setup and registration did, of a card that failed or went away. */
static void release(card *c)
{
    if(c->registered) dos64k_audio_unregister(&c->device);
    if(c->record_registered) dos64k_audio_unregister(&c->record_device);

    if(c->play.frames) dos64k_free(c->play.frames);
    if(c->record.frames) dos64k_free(c->record.frames);

    memset(c, 0, sizeof(*c));
}

/** UAC 2: the rates the clocks of @p f's directions take, asked of them. */
static void ask_clocks(card *c)
{
    uac_direction *directions[2] = {&c->function.play, &c->function.record};
    uint8_t        data[2 + 12 * 16];

    for(int i = 0; i < 2 && c->function.version == 2; i++)
    {
        if(!directions[i]->present || !directions[i]->clock) continue;

        int got = control(c, TYPE_CLASS_GET_IF, REQ_RANGE, CS_RATE << 8,
                          (uint16_t)(directions[i]->clock << 8 | c->function.control), data, sizeof(data));

        if(got >= 2) uac_clock_rates(&directions[i]->setting, data, (size_t)got);
    }
}

/** Says what a card is, on the screen unless /Q, and in the log. */
static void announce(const card *c, uint32_t rate, uint32_t record_rate)
{
    const uac_setting *p = &c->function.play.setting, *r = &c->function.record.setting;

    dos64k_log("usbaudio: %s, UAC %u, %u Hz%s%s", c->name, c->function.version, rate,
               c->function.play.present ? ", plays" : "", c->function.record.present ? ", records" : "");

    if(quiet) return;

    dos64k_print("USBAUDIO.SYS: audio device %d, %s", c->registered ? c->device.index : c->record_device.index,
                 c->name);

    if(c->function.play.present)
        dos64k_print("    plays %u channel%s of %u bits at %u Hz", p->channels, p->channels == 1 ? "" : "s", p->bits,
                     rate);

    if(c->function.record.present)
        dos64k_print("    records %u channel%s of %u bits at %u Hz%s", r->channels, r->channels == 1 ? "" : "s",
                     r->bits, record_rate, c->record_apart ? ", as a device of its own" : "");
}

static void device_ops(card *c, dos64_audio_device *device, const char *name, uint32_t rate, bool plays, bool records)
{
    device->name        = name;
    device->rate        = rate;
    device->context     = c;
    device->input       = records;
    device->start       = start;
    device->stop        = stop;
    device->start_input = records ? start_input : NULL;
    device->stop_input  = records ? stop_input : NULL;
    device->set_volume  = set_volume;
    device->volumes     = 0;

    if(plays) device->volumes |= 1u << DOS64_AUDIO_VOLUME_MASTER;

    // A microphone's terminals are 02xxh, a headset's 0402h.
    if(records)
    {
        uint16_t terminal = c->function.record.terminal;

        device->volumes |=
            1u << (terminal >> 8 == 0x02 || terminal == 0x0402 ? DOS64_AUDIO_VOLUME_MIC : DOS64_AUDIO_VOLUME_LINE);
    }
}

/** Takes an audio function's control interface: its streams set up, and its devices registered. */
static bool take_function(dos64_usb_device *device, const dos64_usb_interface *interface)
{
    card *c = NULL;

    for(int i = 0; i < CARDS && !c; i++)
        if(!cards[i].usb) c = &cards[i];

    if(!c) return false;

    memset(c, 0, sizeof(*c));
    c->high_speed = dos64k_usb_speed(device) >= 3;

    if(!uac_parse(interface->config, interface->config_length, interface->number, c->high_speed, &c->function))
        return false;

    c->usb = device;
    ask_clocks(c);

    uint32_t record_rate = 0, rate = uac_choose_rate(&c->function, &record_rate);
    bool     ok = rate != 0;

    product_name(c, c->name, sizeof(c->name));

    if(ok && c->function.play.present) ok = setup_direction(c, &c->play, &c->function.play, false, rate);

    if(ok && c->function.record.present)
    {
        c->record_apart = c->function.play.present && record_rate != rate;
        ok              = setup_direction(c, &c->record, &c->function.record, true, record_rate);
    }

    if(!ok)
    {
        dos64k_log("usbaudio: %s: %s's streams cannot be set up", interface->name, c->name);
        release(c);
        return false;
    }

    if(c->function.play.present) read_volume_range(c, &c->play);
    if(c->function.record.present) read_volume_range(c, &c->record);

    // Playing, and recording with it; or recording alone, or apart at its own rate.
    bool plays = c->function.play.present, records = c->function.record.present && !c->record_apart;

    device_ops(c, &c->device, c->name, plays ? rate : record_rate, plays, records);
    c->play.device   = &c->device;
    c->record.device = &c->device;
    c->registered    = dos64k_audio_register(&c->device) >= 0;

    if(c->registered && c->record_apart)
    {
        dos64k_format(c->record_name, sizeof(c->record_name), "%s (recording)", c->name);
        device_ops(c, &c->record_device, c->record_name, record_rate, false, true);
        c->record.device     = &c->record_device;
        c->record_registered = dos64k_audio_register(&c->record_device) >= 0;
    }

    if(!c->registered || (c->record_apart && !c->record_registered))
    {
        if(!quiet) dos64k_print("USBAUDIO.SYS: no more audio devices for %s", c->name);

        release(c);
        return false;
    }

    announce(c, rate, record_rate);
    return true;
}

static bool probe(void *context, dos64_usb_device *device, const dos64_usb_interface *interface)
{
    (void)context;

    if(interface->interface_class != 0x01) return false;

    // A streaming interface of a function already taken is the function's.
    if(interface->subclass == 0x02)
    {
        for(int i = 0; i < CARDS; i++)
            if(cards[i].usb == device && (interface->number == cards[i].function.play.setting.interface ||
                                          interface->number == cards[i].function.record.setting.interface))
                return true;

        return false;
    }

    return interface->subclass == 0x01 && take_function(device, interface);
}

/** Unplugged: the device's streams have stopped; its audio devices go. */
static void disconnect(void *context, dos64_usb_device *device)
{
    (void)context;

    for(int i = 0; i < CARDS; i++)
        if(cards[i].usb == device)
        {
            if(!quiet) dos64k_print("USBAUDIO.SYS: %s is gone", cards[i].name);

            release(&cards[i]);
        }
}

static const dos64_usb_driver driver = {"USBAUDIO", NULL, probe, disconnect};

/** Audio control and streaming interfaces, for INSTALLHW (D175). */
static const dos64_usb_class_match classes[] = {
    {0x01, 0x01, 0x00, 0},
    {0x01, 0x01, 0x20, 0},
};

DOS64_DRIVER_HWIDS(DOS64_HWIDS_USB_CLASS, classes);

int DriverEntry(const dos64_driver_info *info)
{
    // ABI 16 brought isochronous streams.
    if(info->abi < 16)
    {
        dos64k_print("USBAUDIO.SYS: needs a DOS64 kernel of driver ABI 16 or later; this one is of ABI %u", info->abi);
        return -DOS64_E_NOT_SUPPORTED;
    }

    // A command line it does not take: it does not load, and says nothing, as the kernel tells the user (D279).
    const drvargs_switch switches[] = {
        { "Q", &quiet},
        {NULL,   NULL}
    };

    if(!drvargs_switches(info->arguments, switches)) return -DOS64_E_INVALID_PARAMETER;

    int r = dos64k_usb_register(&driver);

    if(r < 0) return r;

    if(!quiet) dos64k_print("USBAUDIO.SYS: waiting for USB audio devices");

    return 0;
}