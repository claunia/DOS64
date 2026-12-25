// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file piano.c
 * @brief The keyboard as a piano: each key's press and release from the keyboard's events, a note held while its key
 * is held, and the notes mixed in one audio stream, each shaped by an envelope of attack, decay, sustain and release.
 *
 * PIANO: the row from Z to the comma and the one from Q to I are two octaves of white keys, with the black keys on
 * the rows above them, as a piano's; Up and Down move them an octave; Esc ends. The keys are taken by where they are,
 * by their scan codes, so the piano is the same whatever the keyboard's layout.
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <dos64.h>

#define RATE   44100         ///< Frames a second.
#define BLOCK  (RATE / 100)  ///< Frames mixed at once: a hundredth of a second, so that a key is heard at once.
#define VOICES 16            ///< Notes that sound at once.

#define ATTACK  0.01  ///< Seconds the note takes to rise to its loudest,
#define DECAY   0.25  ///< then to fall to its sustain,
#define SUSTAIN 0.5   ///< which it keeps while its key is held,
#define RELEASE 0.4   ///< and to fall silent once the key is let go.

/** A note that sounds, from its key's press until its release has ended. */
typedef struct
{
    uint8_t key;        ///< Its key's scan code; 0 for a voice that is free.
    int     held;       ///< Its key is still down.
    double  hz, phase;  ///< Its pitch, and where along its period it is, 0 to 1.
    double  time;       ///< Seconds since it started, or since its key was let go.
    double  level;      ///< The envelope where it was when its key was let go.
} voice;

/** The keys, by scan code, and the semitone each is above the C of the octave: two octaves and a note, from Z to I. */
static int semitone(uint8_t key)
{
    static const struct
    {
        uint8_t key;
        int     semitone;
    } keys[] = {
        {0x2C,  0}, // Z  C
        {0x1F,  1}, // S  C#
        {0x2D,  2}, // X  D
        {0x20,  3}, // D  D#
        {0x2E,  4}, // C  E
        {0x2F,  5}, // V  F
        {0x22,  6}, // G  F#
        {0x30,  7}, // B  G
        {0x23,  8}, // H  G#
        {0x31,  9}, // N  A
        {0x24, 10}, // J  A#
        {0x32, 11}, // M  B
        {0x33, 12}, // ,  C
        {0x10, 12}, // Q  C
        {0x03, 13}, // 2  C#
        {0x11, 14}, // W  D
        {0x04, 15}, // 3  D#
        {0x12, 16}, // E  E
        {0x13, 17}, // R  F
        {0x06, 18}, // 5  F#
        {0x14, 19}, // T  G
        {0x07, 20}, // 6  G#
        {0x15, 21}, // Y  A
        {0x08, 22}, // 7  A#
        {0x16, 23}, // U  B
        {0x17, 24}, // I  C
    };

    for(size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        if(keys[i].key == key) return keys[i].semitone;

    return -1;
}

/** The envelope of @p v now, from 0 to 1. */
static double envelope(const voice *v)
{
    if(!v->held) return v->time < RELEASE ? v->level * (1 - v->time / RELEASE) : 0;

    if(v->time < ATTACK) return v->time / ATTACK;

    if(v->time < ATTACK + DECAY) return 1 - (1 - SUSTAIN) * (v->time - ATTACK) / DECAY;

    return SUSTAIN;
}

int main(void)
{
    static const char *const names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

    dos64_audio_format format = {RATE, 1, 16, 0, 4 * BLOCK * sizeof(int16_t)};
    int64_t            stream = dos64_audio_open(-1, &format);

    if(stream < 0)
    {
        printf("There is no sound: error %lld.\n", (long long)-stream);
        return 1;
    }

    printf(" 2 3   5 6 7      S D   G H J\n"
           "Q W E R T Y U I  Z X C V B N M ,\n"
           "Play with these keys; Up and Down move them an octave; Esc ends.\n");

    // In key event mode the keyboard gives each key's press and release, as a game wants them.
    int64_t mode = dos64_keyboard_raw(DOS64_KEYBOARD_MODE_KEYS);

    voice   voices[VOICES];
    int16_t samples[BLOCK];
    int     octave = 4, done = 0;

    memset(voices, 0, sizeof(voices));

    while(!done)
    {
        dos64_key_event events[16];
        int64_t         count = dos64_keyboard_keys(events, 16, 0);

        for(int64_t i = 0; i < count; i++)
        {
            const dos64_key_event *e        = &events[i];
            int                    released = e->flags & DOS64_KEY_EVENT_RELEASED;
            int                    step     = semitone(e->key);

            // A key held repeats its press: the note it plays already sounds.
            if(e->flags & (DOS64_KEY_EVENT_REPEAT | DOS64_KEY_EVENT_CHARACTER)) continue;

            if(e->key == 0x01 && !released)
                done = 1;
            else if((e->key & 0x7F) == 0x48 && !released && octave < 7)
                printf("Octave %d\n", ++octave);
            else if((e->key & 0x7F) == 0x50 && !released && octave > 1)
                printf("Octave %d\n", --octave);
            else if(step >= 0 && released)
            {
                // The note goes on into its release, from where its envelope was.
                for(int n = 0; n < VOICES; n++)
                    if(voices[n].key == e->key && voices[n].held)
                    {
                        voices[n].level = envelope(&voices[n]);
                        voices[n].held  = 0;
                        voices[n].time  = 0;
                    }
            }
            else if(step >= 0)
            {
                // A free voice, or else the one furthest into its release; A4 is 440 Hz.
                int    n    = -1;
                int    note = (octave + 1) * 12 + step;
                double hz   = 440 * pow(2, (note - 69) / 12.0);

                for(int m = 0; m < VOICES && (n < 0 || voices[n].key); m++)
                    if(!voices[m].key || (!voices[m].held && (n < 0 || voices[m].time > voices[n].time))) n = m;

                // With every voice held, the first is taken.
                if(n < 0) n = 0;

                voices[n] = (voice){e->key, 1, hz, 0, 0, 0};
                printf("%s%d, %.1f Hz\n", names[note % 12], note / 12 - 1, hz);
            }
        }

        // A block of every voice's note added together: a sine and two of its harmonics, as a soft string.
        for(int i = 0; i < BLOCK; i++)
        {
            double sum = 0;

            for(int n = 0; n < VOICES; n++)
            {
                voice *v = &voices[n];

                if(!v->key) continue;

                double p = 2 * 3.14159265358979 * v->phase;

                sum += envelope(v) * (sin(p) + 0.4 * sin(2 * p) + 0.2 * sin(3 * p)) / 1.6;
                v->phase += v->hz / RATE;
                v->time += 1.0 / RATE;

                if(v->phase >= 1) v->phase -= 1;

                if(!v->held && v->time >= RELEASE) v->key = 0;
            }

            // A quarter of the loudest for each note, and kept within the loudest when many sound.
            sum *= 0.25;
            samples[i] = (int16_t)(sum > 1 ? 32767 : sum < -1 ? -32767 : sum * 32767);
        }

        // Writing waits while the stream holds four blocks, which paces the loop.
        dos64_audio_write(stream, samples, sizeof(samples));
    }

    dos64_keyboard_raw((int)mode);
    dos64_audio_close(stream, DOS64_AUDIO_CLOSE_DRAIN);

    return 0;
}