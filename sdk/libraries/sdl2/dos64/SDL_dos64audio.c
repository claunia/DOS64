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
 * thread sleeps while a stream has no room, or nothing recorded, and the program runs.
 */
#include "SDL_internal.h"

#ifdef SDL_AUDIO_DRIVER_DOS64

#include <stdint.h>

#include <dos64.h>

#include "SDL_audio.h"
#include "SDL_timer.h"
#include "audio/SDL_audio_c.h"
#include "audio/SDL_sysaudio.h"

#define _THIS SDL_AudioDevice *_this

struct SDL_PrivateAudioData
{
    int64_t stream;
    Uint8  *mixbuf;
};

static void DOS64AUDIO_DetectDevices(void)
{
    dos64_audio_device_info info;
    unsigned                i;

    for (i = 0; dos64_audio_info(i, &info) >= 0; i++) {
        // A handle is the device's number plus one, as none is NULL, which is the default device.
        SDL_AddAudioDevice(SDL_FALSE, info.name, NULL, (void *)(uintptr_t)(i + 1));

        if (info.input) {
            SDL_AddAudioDevice(SDL_TRUE, info.name, NULL, (void *)(uintptr_t)(i + 1));
        }
    }
}

static int DOS64AUDIO_OpenDevice(_THIS, const char *devname)
{
    const int          number = (int)(uintptr_t)_this->handle - 1;  // -1, the default device.
    dos64_audio_format format;
    SDL_AudioFormat    wanted;
    int64_t            result;

    _this->hidden = (struct SDL_PrivateAudioData *)SDL_calloc(1, sizeof(*_this->hidden));

    if (!_this->hidden) {
        return SDL_OutOfMemory();
    }

    _this->hidden->stream = -1;

    for (wanted = SDL_FirstAudioFormat(_this->spec.format); wanted; wanted = SDL_NextAudioFormat()) {
        if (wanted == AUDIO_U8 || wanted == AUDIO_S16LSB) {
            break;
        }
    }

    _this->spec.format   = wanted ? wanted : AUDIO_S16LSB;
    _this->spec.channels = (Uint8)SDL_min(_this->spec.channels, 2);
    _this->spec.freq     = SDL_clamp(_this->spec.freq, 4000, 192000);
    SDL_CalculateAudioSpec(&_this->spec);

    SDL_zero(format);
    format.rate     = (uint32_t)_this->spec.freq;
    format.channels = _this->spec.channels;
    format.bits     = (uint8_t)SDL_AUDIO_BITSIZE(_this->spec.format);
    format.flags    = _this->iscapture ? DOS64_AUDIO_INPUT : 0;
    format.buffer   = _this->spec.size * 2;  // One period playing and one waiting.

    result = dos64_audio_open(number, &format);

    if (result < 0) {
        return SDL_SetError("Couldn't open the audio device: DOS64 error %d", (int)-result);
    }

    _this->hidden->stream = result;
    dos64_audio_set_option(result, DOS64_AUDIO_OPTION_NONBLOCKING, 1);

    if (!_this->iscapture) {
        _this->hidden->mixbuf = (Uint8 *)SDL_malloc(_this->spec.size);

        if (!_this->hidden->mixbuf) {
            return SDL_OutOfMemory();
        }
    }

    return 0;
}

static Uint8 *DOS64AUDIO_GetDeviceBuf(_THIS)
{
    return _this->hidden->mixbuf;
}

static void DOS64AUDIO_PlayDevice(_THIS)
{
    const Uint8 *next = _this->hidden->mixbuf;
    size_t       left = _this->spec.size;

    while (left > 0) {
        const int64_t taken = dos64_audio_write(_this->hidden->stream, next, left);

        if (taken < 0) {
            SDL_OpenedAudioDeviceDisconnected(_this);
            return;
        }

        next += taken;
        left -= (size_t)taken;

        if (left > 0) {
            if (SDL_AtomicGet(&_this->shutdown)) {
                return;
            }

            SDL_Delay(1);
        }
    }

    SDL_Delay(0);
}

static int DOS64AUDIO_CaptureFromDevice(_THIS, void *buffer, int buflen)
{
    for (;;) {
        const int64_t taken = dos64_audio_read(_this->hidden->stream, buffer, (size_t)buflen);

        if (taken != 0) {
            return taken < 0 ? -1 : (int)taken;
        }

        if (SDL_AtomicGet(&_this->shutdown) || !SDL_AtomicGet(&_this->enabled)) {
            return 0;
        }

        SDL_Delay(1);
    }
}

static void DOS64AUDIO_FlushCapture(_THIS)
{
    Uint8 discarded[1024];

    while (dos64_audio_read(_this->hidden->stream, discarded, sizeof(discarded)) > 0) {
    }
}

static void DOS64AUDIO_CloseDevice(_THIS)
{
    if (_this->hidden) {
        if (_this->hidden->stream >= 0) {
            dos64_audio_close(_this->hidden->stream, 0);
        }

        SDL_free(_this->hidden->mixbuf);
        SDL_free(_this->hidden);
        _this->hidden = NULL;
    }
}

static SDL_bool DOS64AUDIO_Init(SDL_AudioDriverImpl *impl)
{
    impl->DetectDevices     = DOS64AUDIO_DetectDevices;
    impl->OpenDevice        = DOS64AUDIO_OpenDevice;
    impl->GetDeviceBuf      = DOS64AUDIO_GetDeviceBuf;
    impl->PlayDevice        = DOS64AUDIO_PlayDevice;
    impl->CaptureFromDevice = DOS64AUDIO_CaptureFromDevice;
    impl->FlushCapture      = DOS64AUDIO_FlushCapture;
    impl->CloseDevice       = DOS64AUDIO_CloseDevice;
    impl->HasCaptureSupport = SDL_TRUE;
    impl->SupportsNonPow2Samples = SDL_TRUE;
    return SDL_TRUE;
}

AudioBootStrap DOS64AUDIO_bootstrap = { "dos64", "SDL DOS64 audio driver", DOS64AUDIO_Init, SDL_FALSE };

#endif