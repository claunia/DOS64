// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file tone.c
 * @brief Sound through an audio stream: the audio devices listed, then a stream opened on the default one and fed a
 * sine, a square, a triangle and a sawtooth wave, a second each, as the program makes them.
 *
 * TONE [hz] plays at 440 Hz, or at the pitch given.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define RATE 44100  ///< Frames a second.

/** One sample of a wave at @p phase, 0 to 1 along its period, from -1 to 1. */
static double wave(int kind, double phase)
{
    switch(kind)
    {
        case 0:
            return sin(2 * 3.14159265358979 * phase);
        case 1:
            return phase < 0.5 ? 1 : -1;
        case 2:
            return phase < 0.5 ? 4 * phase - 1 : 3 - 4 * phase;
        default:
            return 2 * phase - 1;
    }
}

int main(int argc, char **argv)
{
    static const char *const names[] = {"sine", "square", "triangle", "sawtooth"};
    double                   hz      = argc > 1 ? atof(argv[1]) : 440;

    // The devices: each one's name, and whether it plays and records.
    for(unsigned i = 0;; i++)
    {
        dos64_audio_device_info info;

        memset(&info, 0, sizeof(info));

        if(dos64_audio_info(i, &info) < 0) break;

        printf("Device %u: %s, at %u Hz%s\n", i, info.name, info.rate, info.input ? ", records too" : "");
    }

    // A stream of 16-bit mono samples on the default device, -1. Writing to it waits while it is full, so the
    // program runs as fast as the sound plays.
    dos64_audio_format format = {RATE, 1, 16, 0, 0};
    int64_t            stream = dos64_audio_open(-1, &format);

    if(stream < 0)
    {
        printf("No sound: error %lld\n", (long long)-stream);
        return 1;
    }

    int16_t samples[RATE / 10];
    double  phase = 0;

    for(int kind = 0; kind < 4; kind++)
    {
        printf("A %s wave at %.0f Hz\n", names[kind], hz);

        // A second of it, a tenth of a second at a time, at a third of the loudest.
        for(int part = 0; part < 10; part++)
        {
            for(size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); i++)
            {
                samples[i] = (int16_t)(wave(kind, phase) * 32767 / 3);
                phase += hz / RATE;

                if(phase >= 1) phase -= 1;
            }

            dos64_audio_write(stream, samples, sizeof(samples));
        }
    }

    // Closing it with DOS64_AUDIO_CLOSE_DRAIN waits for what it holds to play.
    dos64_audio_close(stream, DOS64_AUDIO_CLOSE_DRAIN);

    return 0;
}