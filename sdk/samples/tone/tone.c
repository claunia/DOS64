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
 * @brief Sound through an audio stream: a stream opened on the default device and fed, as the program makes them, a
 * sine, a square, a triangle or a sawtooth wave, at a pitch the keys change while it plays.
 *
 * TONE [hz] starts at 400 Hz, or at the pitch given. Up and Down change the pitch by a semitone, Page Up and Page
 * Down by an octave, Right and Left by 10 Hz; 1 to 4, or Space for the next, choose the wave; Esc ends.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define RATE  44100        ///< Frames a second.
#define BLOCK (RATE / 50)  ///< Frames made at once: a fiftieth of a second, so that a key is heard at once.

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
    double                   hz      = argc > 1 ? atof(argv[1]) : 400;
    int                      kind    = 0;

    if(hz < 20 || hz > 20000) hz = 400;

    // The default device: the one a stream opens on with -1.
    int64_t                 device = dos64_audio_get_default(DOS64_AUDIO_DEFAULT_OUTPUT);
    dos64_audio_device_info info;

    memset(&info, 0, sizeof(info));

    if(device < 0 || dos64_audio_info((unsigned)device, &info) < 0)
    {
        printf("There is no sound device.\n");
        return 1;
    }

    printf("Playing on device %lld, %s, which plays at %u Hz.\n", (long long)device, info.name, info.rate);

    // A stream of 16-bit mono samples on the default device, holding three blocks at most: writing waits while it
    // is full, so the program runs as fast as the sound plays, and a change is heard within three fiftieths.
    dos64_audio_format format = {RATE, 1, 16, 0, 3 * BLOCK * sizeof(int16_t)};
    int64_t            stream = dos64_audio_open(-1, &format);

    if(stream < 0)
    {
        printf("The stream did not open: error %lld.\n", (long long)-stream);
        return 1;
    }

    printf("Up/Down: a semitone; PgUp/PgDn: an octave; Right/Left: 10 Hz; 1-4 or Space: the wave; Esc: the end.\n");

    int16_t samples[BLOCK];
    double  phase   = 0;
    int     changed = 1, done = 0;

    while(!done)
    {
        if(changed)
        {
            printf("A %s wave at %.1f Hz\n", names[kind], hz);
            changed = 0;
        }

        // A block of the wave, at a third of the loudest, its phase carried on so that a change makes no click.
        for(size_t i = 0; i < BLOCK; i++)
        {
            samples[i] = (int16_t)(wave(kind, phase) * 32767 / 3);
            phase += hz / RATE;

            if(phase >= 1) phase -= 1;
        }

        dos64_audio_write(stream, samples, sizeof(samples));

        // The keys typed meanwhile, without waiting for one: scan code << 8 | character.
        for(int64_t key; (key = dos64_keyboard_read()) >= 0;)
        {
            unsigned scan = (unsigned)(key >> 8 & 0xFF), character = (unsigned)(key & 0xFF);
            double   old = hz;
            int      was = kind;

            if(character == 27)
                done = 1;
            else if(character >= '1' && character <= '4')
                kind = (int)(character - '1');
            else if(character == ' ')
                kind = (kind + 1) % 4;
            else if(scan == 0x48)
                hz *= 1.0594630943592953;
            else if(scan == 0x50)
                hz /= 1.0594630943592953;
            else if(scan == 0x49)
                hz *= 2;
            else if(scan == 0x51)
                hz /= 2;
            else if(scan == 0x4D)
                hz += 10;
            else if(scan == 0x4B)
                hz -= 10;

            // Kept where it is heard and where the rate can make it.
            if(hz < 20 || hz > RATE / 2.0) hz = old;

            changed |= hz != old || kind != was;
        }
    }

    // Closing it without DOS64_AUDIO_CLOSE_DRAIN stops it at once, dropping what it holds.
    dos64_audio_close(stream, 0);

    return 0;
}