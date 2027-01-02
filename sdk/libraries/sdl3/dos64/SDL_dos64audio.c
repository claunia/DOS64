// SPDX-License-Identifier: Zlib
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * This software is provided 'as-is', without any express or implied warranty. In no event will the authors be held
 * liable for any damages arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose, including commercial applications, and to
 * alter it and redistribute it freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not claim that you wrote the original software.
 *    If you use this software in a product, an acknowledgment in the product documentation would be appreciated but is
 *    not required.
 * 2. Altered source versions must be plainly marked as such, and must not be misrepresented as being the original
 *    software.
 * 3. This notice may not be removed or altered from any source distribution.
 */
/**
 * @file SDL_dos64audio.c
 * @brief SDL's audio on DOS64: its streams, played and recorded.
 *
 * DOS64's threads are cooperative, and a call that waits stops them all, so the streams do not wait: SDL's audio
 * thread sleeps while a stream has no room, or nothing recorded, and the program runs. It sleeps in the calls SDL
 * makes to wait, which hold no lock: what does not fit a stream at once is written from there.
 */
#include "SDL_internal.h"

#ifdef SDL_AUDIO_DRIVER_DOS64

#include <stdint.h>

#include <dos64.h>

#include "audio/SDL_sysaudio.h"

struct SDL_PrivateAudioData
{
    int64_t      stream;
    Uint8       *mixbuf;
    const Uint8 *next;  // What the stream has not taken yet of the last buffer.
    int          left;
};

static void DOS64AUDIO_DetectDevices(SDL_AudioDevice **default_playback, SDL_AudioDevice **default_recording)
{
    dos64_audio_device_info info;
    unsigned                i;

    // SDL takes the first of each kind as the default.
    (void)default_playback;
    (void)default_recording;

    for (i = 0; dos64_audio_info(i, &info) >= 0; i++) {
        // A handle is the device's number plus one, as none is NULL.
        SDL_AddAudioDevice(false, info.name, NULL, (void *)(uintptr_t)(i + 1));

        if (info.input) {
            SDL_AddAudioDevice(true, info.name, NULL, (void *)(uintptr_t)(i + 1));
        }
    }
}

static bool DOS64AUDIO_OpenDevice(SDL_AudioDevice *device)
{
    const SDL_AudioFormat *closest;
    dos64_audio_format     format;
    int64_t                result;

    device->hidden = (struct SDL_PrivateAudioData *)SDL_calloc(1, sizeof(*device->hidden));

    if (!device->hidden) {
        return false;
    }

    device->hidden->stream = -1;

    for (closest = SDL_ClosestAudioFormats(device->spec.format); *closest; closest++) {
        if (*closest == SDL_AUDIO_U8 || *closest == SDL_AUDIO_S16LE) {
            break;
        }
    }

    device->spec.format   = *closest ? *closest : SDL_AUDIO_S16LE;
    device->spec.channels = SDL_min(device->spec.channels, 2);
    device->spec.freq     = SDL_clamp(device->spec.freq, 4000, 192000);
    SDL_UpdatedAudioDeviceFormat(device);

    SDL_zero(format);
    format.rate     = (uint32_t)device->spec.freq;
    format.channels = (uint8_t)device->spec.channels;
    format.bits     = (uint8_t)SDL_AUDIO_BITSIZE(device->spec.format);
    format.flags    = device->recording ? DOS64_AUDIO_INPUT : 0;
    format.buffer   = (uint32_t)device->buffer_size * 2;  // One period playing and one waiting.

    result = dos64_audio_open((int)(uintptr_t)device->handle - 1, &format);

    if (result < 0) {
        return SDL_SetError("Couldn't open the audio device: DOS64 error %d", (int)-result);
    }

    device->hidden->stream = result;
    dos64_audio_set_option(result, DOS64_AUDIO_OPTION_NONBLOCKING, 1);

    if (!device->recording) {
        device->hidden->mixbuf = (Uint8 *)SDL_malloc(device->buffer_size);

        if (!device->hidden->mixbuf) {
            return false;
        }
    }

    return true;
}

/* Gives the stream what it has room for of the last buffer. */
static bool write_left(struct SDL_PrivateAudioData *hidden)
{
    const int64_t taken = dos64_audio_write(hidden->stream, hidden->next, (size_t)hidden->left);

    if (taken < 0) {
        return false;
    }

    hidden->next += taken;
    hidden->left -= (int)taken;
    return true;
}

static Uint8 *DOS64AUDIO_GetDeviceBuf(SDL_AudioDevice *device, int *buffer_size)
{
    (void)buffer_size;
    return device->hidden->mixbuf;
}

static bool DOS64AUDIO_PlayDevice(SDL_AudioDevice *device, const Uint8 *buffer, int buflen)
{
    device->hidden->next = buffer;
    device->hidden->left = buflen;
    return write_left(device->hidden);
}

static bool DOS64AUDIO_WaitDevice(SDL_AudioDevice *device)
{
    while (device->hidden->left > 0 && !SDL_GetAtomicInt(&device->shutdown)) {
        SDL_Delay(1);

        if (!write_left(device->hidden)) {
            return false;
        }
    }

    SDL_Delay(0);
    return true;
}

static bool DOS64AUDIO_WaitRecordingDevice(SDL_AudioDevice *device)
{
    // Half a period, in which about as much is recorded.
    SDL_Delay((Uint32)SDL_max(device->sample_frames * 500 / device->spec.freq, 1));
    return true;
}

static int DOS64AUDIO_RecordDevice(SDL_AudioDevice *device, void *buffer, int buflen)
{
    const int64_t taken = dos64_audio_read(device->hidden->stream, buffer, (size_t)buflen);

    return taken < 0 ? -1 : (int)taken;
}

static void DOS64AUDIO_FlushRecording(SDL_AudioDevice *device)
{
    Uint8 discarded[1024];

    while (dos64_audio_read(device->hidden->stream, discarded, sizeof(discarded)) > 0) {
    }
}

static void DOS64AUDIO_CloseDevice(SDL_AudioDevice *device)
{
    if (device->hidden) {
        if (device->hidden->stream >= 0) {
            dos64_audio_close(device->hidden->stream, 0);
        }

        SDL_free(device->hidden->mixbuf);
        SDL_free(device->hidden);
        device->hidden = NULL;
    }
}

static bool DOS64AUDIO_Init(SDL_AudioDriverImpl *impl)
{
    impl->DetectDevices       = DOS64AUDIO_DetectDevices;
    impl->OpenDevice          = DOS64AUDIO_OpenDevice;
    impl->GetDeviceBuf        = DOS64AUDIO_GetDeviceBuf;
    impl->PlayDevice          = DOS64AUDIO_PlayDevice;
    impl->WaitDevice          = DOS64AUDIO_WaitDevice;
    impl->WaitRecordingDevice = DOS64AUDIO_WaitRecordingDevice;
    impl->RecordDevice        = DOS64AUDIO_RecordDevice;
    impl->FlushRecording      = DOS64AUDIO_FlushRecording;
    impl->CloseDevice         = DOS64AUDIO_CloseDevice;
    impl->HasRecordingSupport = true;
    return true;
}

AudioBootStrap DOS64AUDIO_bootstrap = { "dos64", "SDL DOS64 audio driver", DOS64AUDIO_Init, false, false };

#endif