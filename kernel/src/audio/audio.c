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
 * @file audio.c
 * @brief Audio: devices registered by their drivers, programs' streams, mixing in the drivers' interrupts (D163).
 *
 * A driver registers a device that plays, and maybe records, 16-bit stereo at one rate. A program opens streams on
 * it, each with a ring the program writes and the device's interrupt reads: dos64k_audio_fill() mixes every playing
 * stream into the period the driver asks for (mixer.c), and dos64k_audio_captured() hands what was recorded to the
 * recording streams. The device plays while it has streams that play, and records while it has streams that record.
 * Opening and closing change the streams' table with interrupts off, so that an interrupt never sees half of it.
 * WRITE and READ wait for room or data, in the kernel's waits, unless the stream does not wait; they give up after
 * two seconds without progress, as a device that stopped would otherwise hold the program forever.
 */

#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>

#include "arch/cpu.h"
#include "audio/audio.h"
#include "audio/mixer.h"
#include "core/log.h"
#include "core/syscall.h"
#include "core/work.h"
#include "dev/timer.h"
#include "mm/kheap.h"
#include "proc/process.h"

#define DEVICES     4
#define STREAMS     16
#define RING_MAX    (1u << 20)  ///< The largest ring a stream gets.
#define PERIOD_MAX  8192        ///< Frames one fill mixes at most; more are filled in parts.
#define STALL_MS    2000        ///< WRITE and READ give up after this long without progress.
#define VOLUME_FULL 256

typedef struct
{
    bool              used;
    uint64_t          owner;
    int               device;
    bool              input;
    bool              nonblocking;
    uint32_t          left, right;  ///< Its volume, 0 to 256.
    bool              cd;           ///< A CD's audio, the kernel's: the device's CD volume scales it too (D267).
    audio_ring        ring;
    audio_resampler   resampler;
    volatile uint64_t frames;  ///< The device's frames played or recorded.
} stream;

typedef struct
{
    dos64_audio_device *device;
    int32_t            *sums;
    unsigned            playing, recording;  ///< Its streams of each kind.
    uint8_t             volume[5][2];
} device_slot;

static device_slot devices[DEVICES];
static stream      streams[STREAMS];
static int         defaults[2]      = {-1, -1};  ///< The devices chosen to play and to record, or -1.
static uint8_t     system_volume[2] = {100, 100};
static uint32_t    system_gain[2]   = {VOLUME_FULL, VOLUME_FULL};  ///< The system volume squared, 0 to 256.

/** The default device to play (or, with @p input, to record) on: the one chosen, else the first that can; -1. */
static int default_of(bool input)
{
    int chosen = defaults[input];

    if(chosen >= 0 && devices[chosen].device && (!input || devices[chosen].device->input)) return chosen;

    for(int i = 0; i < DEVICES; i++)
        if(devices[i].device && (!input || devices[i].device->input)) return i;

    return -1;
}

#define TONE_LEVEL 6000  ///< A beep's square wave, about a fifth of full scale.

/** The beep on the default device (D168, D169): it holds the device playing, as a stream does, until released. */
static struct
{
    int               device;
    bool              holding;
    uint32_t          step;  ///< The phase's step a frame: hz / rate of 2^32.
    uint32_t          phase;
    volatile uint32_t frames;  ///< Frames of the tone still to play.
} tone = {-1, false, 0, 0, 0};

/// Drivers' side.

DOS64_KERNEL_API int dos64k_audio_register(dos64_audio_device *device)
{
    if(!device || !device->start || !device->stop || device->rate < 8000 || device->rate > 192000)
        return -DOS64_E_INVALID_PARAMETER;

    for(int i = 0; i < DEVICES; i++)
        if(!devices[i].device)
        {
            int32_t *sums = kmalloc(PERIOD_MAX * 2 * sizeof(int32_t));

            if(!sums) return -DOS64_E_NO_MEMORY;

            base_memset(&devices[i], 0, sizeof(devices[i]));
            devices[i].sums = sums;

            // Every control starts at 80 of 100, as cards come up quiet or loud.
            for(int c = 0; c < 5; c++) devices[i].volume[c][0] = devices[i].volume[c][1] = 80;

            device->index     = i;
            devices[i].device = device;

            for(int c = 0; c < 5; c++)
                if(device->set_volume && (device->volumes & (1u << c))) device->set_volume(device, (unsigned)c, 80, 80);

            klog("audio", "device %d: %s at %u Hz%s", i, device->name, device->rate,
                 device->input ? ", with input" : "");
            return i;
        }

    return -DOS64_E_NO_MEMORY;
}

DOS64_KERNEL_API void dos64k_audio_unregister(dos64_audio_device *device)
{
    if(!device || device->index < 0 || device->index >= DEVICES || devices[device->index].device != device) return;

    int      index = device->index;
    uint64_t flags = cpu_save_flags_and_disable();

    // Its streams stay open, but nothing plays them: WRITE gives up on them, and closing them is quiet.
    for(int i = 0; i < STREAMS; i++)
        if(streams[i].used && streams[i].device == index) streams[i].device = -1;

    if(tone.holding && tone.device == index) tone.holding = false;

    for(int i = 0; i < 2; i++)
        if(defaults[i] == index) defaults[i] = -1;

    if(devices[index].playing) device->stop(device);

    if(devices[index].recording && device->stop_input) device->stop_input(device);

    kfree(devices[index].sums);
    base_memset(&devices[index], 0, sizeof(devices[index]));
    device->index = -1;
    cpu_restore_flags(flags);
}

DOS64_KERNEL_API int dos64k_audio_chosen(bool input)
{
    int chosen = defaults[input ? 1 : 0];

    return chosen >= 0 && chosen < DEVICES && devices[chosen].device ? chosen : -1;
}

DOS64_KERNEL_API void dos64k_audio_volume_changed(dos64_audio_device *device, unsigned control, unsigned left,
                                                  unsigned right)
{
    uint64_t flags = cpu_save_flags_and_disable();

    if(device && device->index >= 0 && device->index < DEVICES && devices[device->index].device == device &&
       control <= DOS64_AUDIO_VOLUME_CD)
    {
        devices[device->index].volume[control][0] = (uint8_t)(left > 100 ? 100 : left);
        devices[device->index].volume[control][1] = (uint8_t)(right > 100 ? 100 : right);
    }

    cpu_restore_flags(flags);
}

/** Whether @p device is registered: a driver's interrupt may come after it unregistered. Interrupts off. */
static bool registered(const dos64_audio_device *device)
{ return device && device->index >= 0 && device->index < DEVICES && devices[device->index].device == device; }

DOS64_KERNEL_API void dos64k_audio_fill(dos64_audio_device *device, int16_t *out, uint32_t frames)
{
    // Interrupts off, as unregistering turns them off: a polled driver fills from deferred work.
    uint64_t flags = cpu_save_flags_and_disable();

    // A device no longer registered plays silence.
    if(!registered(device))
    {
        base_memset(out, 0, (size_t)frames * 2 * sizeof(int16_t));
        cpu_restore_flags(flags);
        return;
    }

    device_slot *d = &devices[device->index];

    while(frames)
    {
        uint32_t part = frames < PERIOD_MAX ? frames : PERIOD_MAX;

        base_memset(d->sums, 0, part * 2 * sizeof(int32_t));

        for(int i = 0; i < STREAMS; i++)
        {
            stream *s = &streams[i];

            if(!s->used || s->input || s->device != device->index) continue;

            uint32_t left = s->left, right = s->right;

            // A CD's audio played on the card answers to the CD volume, which the card's own control does not reach.
            if(s->cd)
            {
                left  = left * d->volume[DOS64_AUDIO_VOLUME_CD][0] / 100;
                right = right * d->volume[DOS64_AUDIO_VOLUME_CD][1] / 100;
            }

            uint32_t made = audio_mix(&s->resampler, &s->ring, d->sums, part, left, right);

            s->frames += made;
        }

        if(tone.holding && tone.device == device->index && tone.frames)
        {
            uint32_t n = part < tone.frames ? part : tone.frames;

            for(uint32_t f = 0; f < n; f++, tone.phase += tone.step)
            {
                int32_t v = tone.phase & 0x80000000u ? -TONE_LEVEL : TONE_LEVEL;

                d->sums[2 * f] += v;
                d->sums[2 * f + 1] += v;
            }

            tone.frames -= n;
        }

        // The system volume, over every device's.
        if(system_gain[0] != VOLUME_FULL || system_gain[1] != VOLUME_FULL)
            for(uint32_t f = 0; f < part; f++)
            {
                d->sums[2 * f]     = (int32_t)((int64_t)d->sums[2 * f] * system_gain[0] / VOLUME_FULL);
                d->sums[2 * f + 1] = (int32_t)((int64_t)d->sums[2 * f + 1] * system_gain[1] / VOLUME_FULL);
            }

        audio_clip(d->sums, out, part);
        out += 2 * part;
        frames -= part;
    }

    cpu_restore_flags(flags);
}

DOS64_KERNEL_API void dos64k_audio_captured(dos64_audio_device *device, const int16_t *in, uint32_t frames)
{
    uint64_t flags = cpu_save_flags_and_disable();

    // What a device no longer registered recorded goes nowhere.
    for(int i = 0; registered(device) && i < STREAMS; i++)
    {
        stream *s = &streams[i];

        if(!s->used || !s->input || s->device != device->index) continue;

        audio_capture(&s->resampler, in, frames, &s->ring);
        s->frames += frames;
    }

    cpu_restore_flags(flags);
}

/// Programs' side.

static stream *stream_of(int64_t number)
{
    process *p = process_current();

    if(number < 0 || number >= STREAMS || !streams[number].used || !p || streams[number].owner != p->id) return NULL;

    return &streams[number];
}

static int64_t sys_device_info(syscall_frame *frame)
{
    uint64_t index = SYSCALL_ARG0(frame);

    if(index >= DEVICES || !devices[index].device) return SYSCALL_ERROR(DOS64_E_NO_AUDIO);

    dos64_audio_device     *device = devices[index].device;
    dos64_audio_device_info info;

    base_memset(&info, 0, sizeof(info));
    base_strlcpy(info.name, device->name, sizeof(info.name));
    info.rate    = device->rate;
    info.input   = device->input;
    info.volumes = device->volumes;
    info.streams = devices[index].playing + devices[index].recording;
    return user_write((void *)SYSCALL_ARG1(frame), &info, sizeof(info));
}

/** Closes @p s, stopping its device's playing or recording when it was the last. */
static void close_stream(stream *s)
{
    uint64_t flags = cpu_save_flags_and_disable();
    uint8_t *data  = s->ring.data;
    int      index = s->device;
    bool     input = s->input;

    s->used = false;

    if(index >= 0 && devices[index].device)
    {
        device_slot *d = &devices[index];

        if(input && !--d->recording && d->device->stop_input) d->device->stop_input(d->device);

        if(!input && !--d->playing) d->device->stop(d->device);
    }

    cpu_restore_flags(flags);
    kfree(data);
}

/**
 * Opens a stream on device @p index, -1 for the default, for @p owner, a process or KERNEL_OWNER, its ring @p wanted
 * bytes, a quarter of a second when 0: its number, or a negated DOS64_E_* code.
 */
static int64_t open_stream(int64_t index, const audio_format *format, bool input, uint32_t wanted, uint64_t owner)
{
    // -1 is the default device.
    if(index < 0) index = default_of(input);

    if(index < 0 || index >= DEVICES || !devices[index].device) return SYSCALL_ERROR(DOS64_E_NO_AUDIO);

    device_slot *d = &devices[index];
    audio_format f = *format;

    if(!audio_format_valid(&f)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(input && (!d->device->input || !d->device->start_input)) return SYSCALL_ERROR(DOS64_E_NO_AUDIO);

    // The ring: a power of two, a quarter of a second unless asked otherwise.
    uint32_t size = 4096;

    if(!wanted) wanted = f.rate * audio_frame_bytes(&f) / 4;

    while(size < wanted && size < RING_MAX) size <<= 1;

    int number = -1;

    for(int i = 0; i < STREAMS && number < 0; i++)
        if(!streams[i].used) number = i;

    uint8_t *data = number >= 0 ? kmalloc(size) : NULL;

    if(!data) return SYSCALL_ERROR(number < 0 ? DOS64_E_TOO_MANY_OPEN : DOS64_E_NO_MEMORY);

    stream s;

    base_memset(&s, 0, sizeof(s));
    s.used   = true;
    s.owner  = owner;
    s.device = (int)index;
    s.input  = input;
    s.left = s.right = VOLUME_FULL;
    s.ring           = (audio_ring){data, size, 0, 0};

    if(input)
        audio_capture_init(&s.resampler, d->device->rate, &f);
    else
        audio_resampler_init(&s.resampler, &f, d->device->rate);

    uint64_t  flags = cpu_save_flags_and_disable();
    unsigned *count = input ? &d->recording : &d->playing;
    bool      ok    = true;

    streams[number] = s;

    // The first stream of its kind starts the device, and counts only once it has: one that failed is never stopped.
    if(!d->device)
        ok = false;
    else if(!*count)
        ok = input ? d->device->start_input(d->device) : d->device->start(d->device);

    if(ok)
        ++*count;
    else
        streams[number].used = false;

    cpu_restore_flags(flags);

    if(!ok)
    {
        kfree(data);
        return SYSCALL_ERROR(DOS64_E_GENERAL_FAILURE);
    }

    return number;
}

static int64_t sys_open(syscall_frame *frame)
{
    process           *p = process_current();
    dos64_audio_format format;
    int64_t            status = user_read(&format, (const void *)SYSCALL_ARG1(frame), sizeof(format));

    if(status < 0) return status;

    if(!p) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    audio_format f = {format.rate, format.channels, format.bits};

    return open_stream((int64_t)SYSCALL_ARG0(frame), &f, (format.flags & DOS64_AUDIO_INPUT) != 0, format.buffer, p->id);
}

/// The kernel's own streams, as CD audio's (D267): no process owns them, so none reaches or closes them.

#define KERNEL_OWNER 0  ///< Processes are numbered from 1.

static stream *kernel_stream(int number)
{
    return number >= 0 && number < STREAMS && streams[number].used && streams[number].owner == KERNEL_OWNER
               ? &streams[number]
               : NULL;
}

int audio_kernel_open(const audio_format *format, uint32_t ring, bool cd)
{
    int64_t number = open_stream(-1, format, false, ring, KERNEL_OWNER);

    if(number >= 0) streams[number].cd = cd;

    return (int)number;
}

uint32_t audio_kernel_room(int number)
{
    stream *s = kernel_stream(number);

    return s ? audio_ring_free(&s->ring) : 0;
}

uint32_t audio_kernel_queued(int number)
{
    stream *s = kernel_stream(number);

    return s ? audio_ring_used(&s->ring) : 0;
}

uint32_t audio_kernel_write(int number, const void *data, uint32_t length)
{
    stream *s = kernel_stream(number);

    return s ? audio_ring_write(&s->ring, data, length) : 0;
}

void audio_kernel_volume(int number, uint8_t left, uint8_t right)
{
    stream *s = kernel_stream(number);

    if(!s) return;

    s->left  = left * VOLUME_FULL / 255u;
    s->right = right * VOLUME_FULL / 255u;
}

void audio_kernel_close(int number)
{
    stream *s = kernel_stream(number);

    if(s) close_stream(s);
}

/** WRITE and READ: moves bytes between the program and the ring, waiting for room or data unless it does not wait. */
static int64_t transfer(syscall_frame *frame, bool writing)
{
    stream  *s      = stream_of((int64_t)SYSCALL_ARG0(frame));
    uint8_t *user   = (uint8_t *)SYSCALL_ARG1(frame);
    size_t   length = SYSCALL_ARG2(frame), done = 0;
    uint64_t last = timer_ticks();
    uint8_t  chunk[1024];

    if(!s || s->input == writing) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    while(done < length)
    {
        uint32_t room = writing ? audio_ring_free(&s->ring) : audio_ring_used(&s->ring);
        uint32_t n    = (uint32_t)(length - done < sizeof(chunk) ? length - done : sizeof(chunk));

        if(n > room) n = room;

        // Whole frames only, so that the mixer never reads half of one.
        n -= n % audio_frame_bytes(&s->resampler.format);

        if(n)
        {
            int64_t status;

            if(writing)
            {
                if((status = user_read(chunk, user + done, n)) < 0) return status;

                audio_ring_write(&s->ring, chunk, n);
            }
            else
            {
                audio_ring_read(&s->ring, chunk, n);

                if((status = user_write(user + done, chunk, n)) < 0) return status;
            }

            done += n;
            last = timer_ticks();
            continue;
        }

        if(s->nonblocking || (!writing && done) || s->device < 0 || timer_ticks() - last > STALL_MS) break;

        kernel_wait();
    }

    return (int64_t)done;
}

static int64_t sys_write(syscall_frame *frame) { return transfer(frame, true); }

static int64_t sys_read(syscall_frame *frame) { return transfer(frame, false); }

static int64_t sys_status(syscall_frame *frame)
{
    stream *s = stream_of((int64_t)SYSCALL_ARG0(frame));

    if(!s) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    dos64_audio_status status;

    base_memset(&status, 0, sizeof(status));
    status.queued    = audio_ring_used(&s->ring);
    status.room      = audio_ring_free(&s->ring);
    status.frames    = s->frames;
    status.underruns = s->resampler.underruns;
    return user_write((void *)SYSCALL_ARG1(frame), &status, sizeof(status));
}

static int64_t sys_close(syscall_frame *frame)
{
    stream *s = stream_of((int64_t)SYSCALL_ARG0(frame));

    if(!s) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    // Draining waits for the ring to empty, while the device takes it.
    if((SYSCALL_ARG1(frame) & DOS64_AUDIO_CLOSE_DRAIN) && !s->input)
    {
        uint32_t last  = audio_ring_used(&s->ring);
        uint64_t since = timer_ticks();

        while(audio_ring_used(&s->ring) >= audio_frame_bytes(&s->resampler.format) && s->device >= 0 &&
              timer_ticks() - since < STALL_MS)
        {
            if(audio_ring_used(&s->ring) != last)
            {
                last  = audio_ring_used(&s->ring);
                since = timer_ticks();
            }

            kernel_wait();
        }
    }

    close_stream(s);
    return 0;
}

/** A volume, left | right << 8 with each 0 to 100, as 0 to 256. */
static uint32_t scale(uint64_t value, int shift)
{
    uint32_t v = (uint32_t)(value >> shift) & 0xFF;

    return (v > 100 ? 100 : v) * VOLUME_FULL / 100;
}

static int64_t sys_set_option(syscall_frame *frame)
{
    stream  *s     = stream_of((int64_t)SYSCALL_ARG0(frame));
    uint64_t value = SYSCALL_ARG2(frame);

    if(!s) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    switch(SYSCALL_ARG1(frame))
    {
        case DOS64_AUDIO_OPTION_NONBLOCKING:
            s->nonblocking = value != 0;
            return 0;
        case DOS64_AUDIO_OPTION_VOLUME:
            s->left  = scale(value, 0);
            s->right = scale(value, 8);
            return 0;
        default:
            return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
    }
}

static device_slot *control_of(syscall_frame *frame)
{
    uint64_t index = SYSCALL_ARG0(frame), control = SYSCALL_ARG1(frame);

    if(index >= DEVICES || !devices[index].device || control > DOS64_AUDIO_VOLUME_CD ||
       !(devices[index].device->volumes & (1u << control)))
        return NULL;

    return &devices[index];
}

/** Whether the call names the system's volume. */
static bool system_control(syscall_frame *frame)
{ return SYSCALL_ARG0(frame) == DOS64_AUDIO_SYSTEM && SYSCALL_ARG1(frame) == DOS64_AUDIO_VOLUME_MASTER; }

static int64_t sys_get_volume(syscall_frame *frame)
{
    if(system_control(frame)) return system_volume[0] | system_volume[1] << 8;

    device_slot *d = control_of(frame);

    if(!d) return SYSCALL_ERROR(DOS64_E_NO_AUDIO);

    return d->volume[SYSCALL_ARG1(frame)][0] | d->volume[SYSCALL_ARG1(frame)][1] << 8;
}

static int64_t sys_set_volume(syscall_frame *frame)
{
    device_slot *d = control_of(frame);
    uint64_t     v = SYSCALL_ARG2(frame);

    // The system's: squared, as loudness goes, over the devices' samples.
    if(system_control(frame))
    {
        for(int side = 0; side < 2; side++)
        {
            uint32_t level = (uint32_t)(v >> (8 * side)) & 0xFF;

            level               = level > 100 ? 100 : level;
            system_volume[side] = (uint8_t)level;
            system_gain[side]   = level * level * VOLUME_FULL / 10000;
        }

        return 0;
    }

    if(!d) return SYSCALL_ERROR(DOS64_E_NO_AUDIO);

    unsigned control = (unsigned)SYSCALL_ARG1(frame), left = v & 0xFF, right = (v >> 8) & 0xFF;

    left                  = left > 100 ? 100 : left;
    right                 = right > 100 ? 100 : right;
    d->volume[control][0] = (uint8_t)left;
    d->volume[control][1] = (uint8_t)right;

    if(d->device->set_volume) d->device->set_volume(d->device, control, left, right);

    return 0;
}

void audio_beep(uint32_t hz, uint32_t milliseconds)
{
    uint64_t flags = cpu_save_flags_and_disable();
    int      index = default_of(false);

    if(tone.holding && tone.device != index) audio_beep_release();

    if(index >= 0)
    {
        device_slot *d = &devices[index];

        // A silence keeps the device it holds, for the next tone.
        tone.frames = hz ? (uint32_t)((uint64_t)d->device->rate * milliseconds / 1000) : 0;

        if(hz)
        {
            tone.step = (uint32_t)(((uint64_t)hz << 32) / d->device->rate);

            if(!tone.holding)
            {
                tone.device  = index;
                tone.holding = true;
                tone.phase   = 0;

                if(!d->playing++ && !d->device->start(d->device))
                {
                    d->playing--;
                    tone.holding = false;
                }
            }
        }
    }

    cpu_restore_flags(flags);
}

void audio_beep_release(void)
{
    uint64_t flags = cpu_save_flags_and_disable();

    if(tone.holding && devices[tone.device].device)
    {
        device_slot *d = &devices[tone.device];

        tone.frames = 0;

        if(!--d->playing) d->device->stop(d->device);
    }

    tone.holding = false;
    cpu_restore_flags(flags);
}

static int64_t sys_get_default(syscall_frame *frame)
{
    uint64_t which = SYSCALL_ARG0(frame);

    if(which > DOS64_AUDIO_DEFAULT_INPUT) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    int index = default_of(which == DOS64_AUDIO_DEFAULT_INPUT);

    return index < 0 ? SYSCALL_ERROR(DOS64_E_NO_AUDIO) : index;
}

static int64_t sys_set_default(syscall_frame *frame)
{
    uint64_t which = SYSCALL_ARG0(frame), index = SYSCALL_ARG1(frame);

    if(which > DOS64_AUDIO_DEFAULT_INPUT) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(index >= DEVICES || !devices[index].device ||
       (which == DOS64_AUDIO_DEFAULT_INPUT && !devices[index].device->input))
        return SYSCALL_ERROR(DOS64_E_NO_AUDIO);

    defaults[which] = (int)index;
    return 0;
}

void audio_process_ended(uint64_t owner)
{
    for(int i = 0; i < STREAMS; i++)
        if(streams[i].used && streams[i].owner == owner) close_stream(&streams[i]);
}

void audio_syscalls_init(void)
{
    syscall_register(DOS64_SYS_AUDIO_DEVICE_INFO, sys_device_info);
    syscall_register(DOS64_SYS_AUDIO_OPEN, sys_open);
    syscall_register(DOS64_SYS_AUDIO_WRITE, sys_write);
    syscall_register(DOS64_SYS_AUDIO_READ, sys_read);
    syscall_register(DOS64_SYS_AUDIO_STATUS, sys_status);
    syscall_register(DOS64_SYS_AUDIO_CLOSE, sys_close);
    syscall_register(DOS64_SYS_AUDIO_SET_OPTION, sys_set_option);
    syscall_register(DOS64_SYS_AUDIO_GET_VOLUME, sys_get_volume);
    syscall_register(DOS64_SYS_AUDIO_SET_VOLUME, sys_set_volume);
    syscall_register(DOS64_SYS_AUDIO_GET_DEFAULT, sys_get_default);
    syscall_register(DOS64_SYS_AUDIO_SET_DEFAULT, sys_set_default);
}