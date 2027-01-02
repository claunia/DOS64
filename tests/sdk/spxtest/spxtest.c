// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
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
 * @file spxtest.c
 * @brief Checks the SDK's SpeexDSP: its resampler, echo canceller, noise suppressor, jitter buffer and ring buffer.
 */

#include <math.h>
#include <speex/speex_buffer.h>
#include <speex/speex_echo.h>
#include <speex/speex_jitter.h>
#include <speex/speex_preprocess.h>
#include <speex/speex_resampler.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                            \
    do                                                              \
    {                                                               \
        if(!(condition))                                            \
        {                                                           \
            printf("spxtest: line %d: %s\n", __LINE__, #condition); \
            exit(1);                                                \
        }                                                           \
    } while(0)

#define FRAME  160 /* 20 ms at 8000 Hz */
#define FRAMES 300

static unsigned seed = 1;

static spx_int16_t noise(int amplitude)
{
    seed = seed * 1103515245u + 12345u;
    return (spx_int16_t)((int)((seed >> 16) % (2 * amplitude)) - amplitude);
}

static double energy(const spx_int16_t *samples, int count)
{
    double sum = 0;

    for(int i = 0; i < count; i++)
        sum += (double)samples[i] * samples[i];

    return sum / count;
}

/* A 400 Hz tone from 8000 Hz to 48000 Hz keeps its level and its pitch. */
static void check_resampler(void)
{
    static spx_int16_t   in[8000], out[48000];
    int                  error;
    SpeexResamplerState *resampler = speex_resampler_init(1, 8000, 48000, 8, &error);
    spx_uint32_t         used = 8000, got = 48000;
    int                  crossings = 0;

    CHECK(resampler != NULL && error == RESAMPLER_ERR_SUCCESS);

    for(int i = 0; i < 8000; i++)
        in[i] = (spx_int16_t)(10000.0 * sin(6.283185307 * 400.0 * i / 8000.0));

    CHECK(speex_resampler_process_int(resampler, 0, in, &used, out, &got) == RESAMPLER_ERR_SUCCESS);
    CHECK(used == 8000 && got > 47000);

    for(int i = 4801; i < 43200; i++)
        crossings += out[i - 1] < 0 && out[i] >= 0;

    CHECK(crossings >= 319 && crossings <= 321);
    CHECK(fabs(energy(out + 4800, 38400) / (10000.0 * 10000.0 / 2) - 1) < 0.05);
    speex_resampler_destroy(resampler);
}

/* The microphone hears only what was played, a little later and weaker, which the canceller takes away. */
static void check_echo(void)
{
    static spx_int16_t played[FRAMES * FRAME], heard[FRAMES * FRAME];
    spx_int16_t        out[FRAME];
    SpeexEchoState    *echo = speex_echo_state_init(FRAME, 1024);
    int                rate = 8000;
    double             before = 0, after = 0;

    CHECK(echo != NULL && speex_echo_ctl(echo, SPEEX_ECHO_SET_SAMPLING_RATE, &rate) == 0);

    for(int i = 0; i < FRAMES * FRAME; i++)
    {
        played[i] = noise(8000);
        heard[i]  = i >= 80 ? (spx_int16_t)(played[i - 80] / 2) : 0;
    }

    for(int frame = 0; frame < FRAMES; frame++)
    {
        speex_echo_cancellation(echo, heard + frame * FRAME, played + frame * FRAME, out);

        if(frame >= FRAMES - 50)
        {
            before += energy(heard + frame * FRAME, FRAME);
            after += energy(out, FRAME);
        }
    }

    CHECK(after < before / 100); /* 20 dB of the echo gone, at the least. */
    speex_echo_state_destroy(echo);
}

/* Steady noise is turned down. */
static void check_preprocessor(void)
{
    SpeexPreprocessState *state = speex_preprocess_state_init(FRAME, 8000);
    spx_int16_t           frame[FRAME];
    int                   on = 1;
    double                before = 0, after = 0;

    CHECK(state != NULL && speex_preprocess_ctl(state, SPEEX_PREPROCESS_SET_DENOISE, &on) == 0);

    for(int i = 0; i < FRAMES; i++)
    {
        for(int j = 0; j < FRAME; j++)
            frame[j] = noise(1000);

        if(i >= FRAMES - 50) before += energy(frame, FRAME);

        speex_preprocess_run(state, frame);

        if(i >= FRAMES - 50) after += energy(frame, FRAME);
    }

    CHECK(after < before / 4);
    speex_preprocess_state_destroy(state);
}

/* Packets that arrive out of order come out in order, and what was written to a ring buffer is read back. */
static void check_buffers(void)
{
    JitterBuffer      *jitter = jitter_buffer_init(1);
    char               data[4], ring[8];
    const spx_uint32_t order[] = {0, 2, 1, 3};
    SpeexBuffer       *buffer = speex_buffer_init(16);

    CHECK(jitter != NULL && buffer != NULL);

    for(int i = 0; i < 4; i++)
    {
        JitterBufferPacket packet;

        memset(&packet, 0, sizeof(packet));
        data[0]          = (char)('A' + order[i]);
        packet.data      = data;
        packet.len       = 1;
        packet.timestamp = order[i];
        packet.span      = 1;
        jitter_buffer_put(jitter, &packet);
    }

    for(int i = 0; i < 4; i++)
    {
        JitterBufferPacket packet;
        spx_int32_t        offset;

        packet.data = data;
        packet.len  = sizeof(data);
        CHECK(jitter_buffer_get(jitter, &packet, 1, &offset) == JITTER_BUFFER_OK && data[0] == 'A' + i);
        jitter_buffer_tick(jitter);
    }

    jitter_buffer_destroy(jitter);
    CHECK(speex_buffer_write(buffer, "SpeexDSP", 8) == 8 && speex_buffer_get_available(buffer) == 8);
    CHECK(speex_buffer_read(buffer, ring, 8) == 8 && memcmp(ring, "SpeexDSP", 8) == 0);
    speex_buffer_destroy(buffer);
}

int main(void)
{
    check_resampler();
    check_echo();
    check_preprocessor();
    check_buffers();
    puts("spxtest: ok");
    return 0;
}