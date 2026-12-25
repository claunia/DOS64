// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file beep.c
 * @brief Beeps on the PC speaker and the sound card at once, as dos64_beep() sounds them: a tone of a given pitch and
 * length, and a tune of them, written as notes.
 *
 * BEEP sounds a test tone of 400 Hz, then plays the tune; BEEP hz [milliseconds] sounds one tone, of half a second
 * unless told.
 */

#include <stdio.h>
#include <stdlib.h>

#include <dos64.h>

/** Sounds @p hz for @p milliseconds and waits for it to end: dos64_beep() returns at once. 0 Hz is a rest. */
static void tone(unsigned hz, unsigned milliseconds)
{
    dos64_beep(hz, milliseconds);
    dos64_sleep(milliseconds);
}

/** The pitch of a note: A4 is 440 Hz, and each semitone 2^(1/12) times the one below. */
static unsigned pitch(int semitones_from_a4)
{
    double hz = 440;

    for(int i = 0; i < semitones_from_a4; i++) hz *= 1.0594630943592953;

    for(int i = 0; i > semitones_from_a4; i--) hz /= 1.0594630943592953;

    return (unsigned)(hz + 0.5);
}

int main(int argc, char **argv)
{
    if(argc >= 2)
    {
        unsigned hz = (unsigned)atoi(argv[1]), milliseconds = argc > 2 ? (unsigned)atoi(argv[2]) : 500;

        printf("%u Hz for %u ms\n", hz, milliseconds);
        tone(hz, milliseconds);
        return 0;
    }

    // A tune as notes: C D E F G A B, sharps with #, lengths in eighths, R a rest, 0 the end. Ode to Joy.
    static const char tune[]  = "E2E2F2G2G2F2E2D2C2C2D2E2E3D1D4E2E2F2G2G2F2E2D2C2C2D2E2D3C1C4";
    static const int  steps[] = {['C' - 'A'] = -9, ['D' - 'A'] = -7, ['E' - 'A'] = -5, ['F' - 'A'] = -4,
                                 ['G' - 'A'] = -2, ['A' - 'A'] = 0,  ['B' - 'A'] = 2};
    const unsigned    eighth  = 150;

    // A test tone first, at 400 Hz, which is easy on the ears.
    printf("A test tone of 400 Hz for half a second\n");
    tone(400, 500);
    tone(0, 250);

    printf("Ode to Joy, on the PC speaker and the sound card\n");

    for(const char *note = tune; *note;)
    {
        char     letter = *note++;
        unsigned hz     = 0;

        if(letter >= 'A' && letter <= 'G')
        {
            int semitones = steps[letter - 'A'];

            if(*note == '#')
            {
                semitones++;
                note++;
            }

            hz = pitch(semitones);
        }

        unsigned length = (unsigned)(*note++ - '0') * eighth;

        putchar(letter);
        fflush(stdout);

        // Each note a little shorter than its length, so that two of the same are heard as two.
        tone(hz, length - 20);
        tone(0, 20);
    }

    putchar('\n');

    return 0;
}