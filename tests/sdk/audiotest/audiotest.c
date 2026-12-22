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
 * @file audiotest.c
 * @brief AUDIOTEST.EXE: checks DOS64's audio interface (D163).
 *
 *     AUDIOTEST LIST                                     the devices, their rates, inputs and volume controls
 *     AUDIOTEST TONE [hz [seconds [rate [bits [channels]]]]]   plays a sine tone, 440 Hz for 2 s at 44100 Hz 16-bit
 *                                                        stereo unless given, then says how it went
 *     AUDIOTEST RECORD file.wav [seconds [hz [rate]]]    records 3 s unless given, 16-bit stereo at 44100 Hz or
 *                                                        rate, and says its peak and RMS levels and the frames
 *                                                        lost; with hz other than 0, plays a tone of hz on the
 *                                                        default output meanwhile, for a microphone to hear
 *     AUDIOTEST VOLUME [device control [left [right]]]   shows a device's volumes, or sets one (0 to 100)
 *
 * TONE and RECORD use the default device, or device n after /D:n anywhere on the command line.
 *
 * Each ends with "AUDIOTEST: passed" or "AUDIOTEST: FAILED", and exit code 0 or 1.
 */

#include <dos64.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const controls[] = {"MASTER", "PCM", "LINE", "MIC", "CD"};

static int fail(const char *what, int64_t error)
{
    printf("AUDIOTEST: %s (error %lld)\n", what, (long long)-error);
    return 1;
}

static int list(void)
{
    dos64_audio_device_info info;
    unsigned                count = 0;

    for(unsigned i = 0; dos64_audio_info(i, &info) >= 0; i++, count++)
    {
        printf("Device %u: %s, %u Hz%s; volumes:", i, info.name, info.rate, info.input ? ", input" : "");

        for(unsigned c = 0; c < 5; c++)
            if(info.volumes & (1u << c)) printf(" %s", controls[c]);

        printf("\n");
    }

    if(!count) printf("No audio device: load a sound card's driver.\n");

    return count ? 0 : 1;
}

/// The device TONE and RECORD use: -1, the default, unless /D:n names one.
static int device = -1;

static int tone(int argc, char **argv)
{
    double             hz      = argc > 0 ? atof(argv[0]) : 440;
    double             seconds = argc > 1 ? atof(argv[1]) : 2;
    dos64_audio_format format  = {argc > 2 ? (uint32_t)atoi(argv[2]) : 44100, argc > 4 ? (uint8_t)atoi(argv[4]) : 2,
                                  argc > 3 ? (uint8_t)atoi(argv[3]) : 16, 0, 0};
    int64_t            stream  = dos64_audio_open(device, &format);

    if(stream < 0) return fail("the stream cannot be opened", stream);

    uint32_t frames = (uint32_t)(seconds * format.rate), frame_bytes = format.channels * format.bits / 8u;
    uint8_t  buffer[4096];
    uint32_t at = 0;

    printf("Playing %g Hz for %g s at %u Hz, %u-bit, %s.\n", hz, seconds, format.rate, format.bits,
           format.channels == 1 ? "mono" : "stereo");

    while(at < frames)
    {
        uint32_t n = 0;

        for(; n + frame_bytes <= sizeof(buffer) && at < frames; at++)
        {
            double value = sin(2 * 3.14159265358979 * hz * at / format.rate) * 0.5;

            for(unsigned c = 0; c < format.channels; c++)
                if(format.bits == 8)
                    buffer[n++] = (uint8_t)(128 + value * 127);
                else
                {
                    int16_t sample = (int16_t)(value * 32767);

                    buffer[n++] = (uint8_t)sample;
                    buffer[n++] = (uint8_t)(sample >> 8);
                }
        }

        int64_t written = dos64_audio_write(stream, buffer, n);

        if(written < (int64_t)n)
        {
            dos64_audio_close(stream, 0);
            return fail("the device stopped taking samples", written < 0 ? written : 0);
        }
    }

    dos64_audio_status status;

    dos64_audio_get_status(stream, &status);
    dos64_audio_close(stream, DOS64_AUDIO_CLOSE_DRAIN);
    printf("Played; %u underrun%s.\n", status.underruns, status.underruns == 1 ? "" : "s");
    return 0;
}

static void put32(uint8_t *p, uint32_t v)
{
    for(int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static int record(int argc, char **argv)
{
    if(argc < 1)
    {
        printf("AUDIOTEST RECORD file.wav [seconds [hz [rate]]]\n");
        return 1;
    }

    double             seconds = argc > 1 ? atof(argv[1]) : 3;
    dos64_audio_format format  = {argc > 3 ? (uint32_t)atoi(argv[3]) : 44100, 2, 16, DOS64_AUDIO_INPUT, 0};
    int64_t            stream  = dos64_audio_open(device, &format);

    if(stream < 0) return fail("the input cannot be opened", stream);

    FILE *file = fopen(argv[0], "wb");

    if(!file)
    {
        dos64_audio_close(stream, 0);
        printf("AUDIOTEST: %s cannot be created\n", argv[0]);
        return 1;
    }

    uint32_t total = (uint32_t)(seconds * format.rate) * 4, got = 0;
    uint8_t  header[44] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16,  0,   0,   0,
                           1,   0,   2,   0,   0, 0, 0, 0, 0,   0,   0,   0,   4,   0,   16,  0,   'd', 'a', 't', 'a'};
    uint8_t  buffer[4096];
    int      peak    = 0;
    double   squares = 0;
    uint32_t zeros   = 0;

    // A tone meanwhile, on the default output, fed as it has room.
    double             hz      = argc > 2 ? atof(argv[2]) : 0;
    dos64_audio_format out     = {44100, 2, 16, 0, 0};
    int64_t            speaker = hz > 0 ? dos64_audio_open(-1, &out) : -1;
    uint32_t           played = 0, pending = 0, offset = 0;
    int16_t            tone[512 * 2];

    if(hz > 0 && speaker < 0) printf("AUDIOTEST: the default output cannot play the tone\n");
    if(speaker >= 0) dos64_audio_set_option(speaker, DOS64_AUDIO_OPTION_NONBLOCKING, 1);

    put32(header + 24, format.rate);
    put32(header + 28, format.rate * 4);
    fwrite(header, 1, sizeof(header), file);

    while(got < total)
    {
        while(speaker >= 0)
        {
            if(!pending)
            {
                for(unsigned f = 0; f < 512; f++, played++)
                    tone[2 * f] = tone[2 * f + 1] = (int16_t)(sin(2 * 3.14159265358979 * hz * played / 44100) * 16000);

                pending = sizeof(tone);
                offset  = 0;
            }

            int64_t w = dos64_audio_write(speaker, (uint8_t *)tone + offset, pending);

            if(w <= 0) break;

            offset += (uint32_t)w;
            pending -= (uint32_t)w;
        }

        int64_t n = dos64_audio_read(stream, buffer, total - got < sizeof(buffer) ? total - got : sizeof(buffer));

        if(n <= 0) break;

        fwrite(buffer, 1, (size_t)n, file);
        got += (uint32_t)n;

        // How loud it was: a silent input gives zeros, a working microphone at least its noise.
        for(int64_t i = 0; i + 1 < n; i += 2)
        {
            int sample = (int16_t)(buffer[i] | buffer[i + 1] << 8);

            if(!sample) zeros++;
            if(abs(sample) > peak) peak = abs(sample);
            squares += (double)sample * sample;
        }
    }

    put32(header + 4, 36 + got);
    put32(header + 40, got);
    fseek(file, 0, SEEK_SET);
    fwrite(header, 1, sizeof(header), file);
    fclose(file);

    // Frames that came while the ring was full are lost: the program read too slowly.
    dos64_audio_status status;

    dos64_audio_get_status(stream, &status);
    dos64_audio_close(stream, 0);

    if(speaker >= 0) dos64_audio_close(speaker, 0);

    printf("Recorded %u bytes to %s.\n", got, argv[0]);

    if(got >= 2)
    {
        double rms = sqrt(squares / (got / 2));

        printf("Peak %d (%.1f dBFS), RMS %.0f (%.1f dBFS), %u of %u samples zero.\n", peak,
               peak ? 20 * log10(peak / 32768.0) : -96.0, rms, rms > 0 ? 20 * log10(rms / 32768.0) : -96.0, zeros,
               got / 2);
        printf("%u frame%s lost to a full ring.\n", status.underruns, status.underruns == 1 ? "" : "s");
    }

    return got == total ? 0 : 1;
}

static int volume(int argc, char **argv)
{
    if(argc >= 3)
    {
        unsigned device = (unsigned)atoi(argv[0]), control = 0, left = (unsigned)atoi(argv[2]);
        unsigned right = argc > 3 ? (unsigned)atoi(argv[3]) : left;

        while(control < 5 && dos64_stricmp(argv[1], controls[control])) control++;

        int64_t r = dos64_audio_set_volume(device, control, left, right);

        return r < 0 ? fail("the volume cannot be set", r) : 0;
    }

    dos64_audio_device_info info;

    for(unsigned i = 0; dos64_audio_info(i, &info) >= 0; i++)
        for(unsigned c = 0; c < 5; c++)
        {
            int64_t v = dos64_audio_get_volume(i, c);

            if(v >= 0)
                printf("Device %u %-6s %3lld %3lld\n", i, controls[c], (long long)(v & 0xFF), (long long)(v >> 8));
        }

    return 0;
}

int main(int argc, char **argv)
{
    int failed;

    // /D:n, anywhere, chooses the device; the other arguments close up.
    for(int i = 1; i < argc; i++)
        if(argv[i][0] == '/' && (argv[i][1] == 'D' || argv[i][1] == 'd') && argv[i][2] == ':')
        {
            device = atoi(argv[i] + 3);

            for(int j = i--; j + 1 < argc; j++) argv[j] = argv[j + 1];

            argc--;
        }

    if(argc < 2)
    {
        printf("AUDIOTEST LIST\nAUDIOTEST TONE [hz [seconds [rate [bits [channels]]]]]\n"
               "AUDIOTEST RECORD file.wav [seconds [hz [rate]]]\nAUDIOTEST VOLUME [device control [left [right]]]\n"
               "/D:n plays or records with device n.\n");
        return 1;
    }

    if(!dos64_stricmp(argv[1], "LIST"))
        failed = list();
    else if(!dos64_stricmp(argv[1], "TONE"))
        failed = tone(argc - 2, argv + 2);
    else if(!dos64_stricmp(argv[1], "RECORD"))
        failed = record(argc - 2, argv + 2);
    else if(!dos64_stricmp(argv[1], "VOLUME"))
        failed = volume(argc - 2, argv + 2);
    else
    {
        printf("AUDIOTEST: %s is not a test\n", argv[1]);
        return 1;
    }

    printf("AUDIOTEST: %s\n", failed ? "FAILED" : "passed");
    return failed;
}