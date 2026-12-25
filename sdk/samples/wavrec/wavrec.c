// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file wavrec.c
 * @brief A WAV file recorded from the input: a stream that records opened on the default input, read a tenth of a
 * second at a time into the file, with a level meter of the loudest sample of each tenth.
 *
 * WAVREC file.wav [seconds] [hz] records 16-bit mono, for 5 seconds at 22050 Hz unless told; a key stops it sooner.
 * WAVPLAY plays what it recorded.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

/** Writes @p value into @p p as @p bytes little-endian bytes, as RIFF has its numbers. */
static void put_little(uint8_t *p, uint32_t value, int bytes)
{
    for(int i = 0; i < bytes; i++) p[i] = (uint8_t)(value >> 8 * i);
}

/** The 44 bytes of a WAV file's header, for @p data_bytes bytes of 16-bit mono samples at @p rate. */
static void make_header(uint8_t *header, unsigned rate, uint32_t data_bytes)
{
    memcpy(header, "RIFF", 4);
    put_little(header + 4, 36 + data_bytes, 4);
    memcpy(header + 8, "WAVEfmt ", 8);
    put_little(header + 16, 16, 4);        // The fmt chunk's size,
    put_little(header + 20, 1, 2);         // PCM,
    put_little(header + 22, 1, 2);         // one channel,
    put_little(header + 24, rate, 4);      // its rate,
    put_little(header + 28, rate * 2, 4);  // bytes a second,
    put_little(header + 32, 2, 2);         // bytes a frame
    put_little(header + 34, 16, 2);        // and bits a sample.
    memcpy(header + 36, "data", 4);
    put_little(header + 40, data_bytes, 4);
}

int main(int argc, char **argv)
{
    if(argc < 2)
    {
        printf("WAVREC file.wav [seconds] [hz]\n");
        return 1;
    }

    unsigned seconds = argc > 2 ? (unsigned)atoi(argv[2]) : 5;
    unsigned rate    = argc > 3 ? (unsigned)atoi(argv[3]) : 22050;

    if(!seconds || rate < 4000 || rate > 192000)
    {
        printf("Give a length in seconds, and a rate from 4000 to 192000 Hz.\n");
        return 1;
    }

    // The default input, and the stream that records from it, DOS64_AUDIO_INPUT in its flags.
    int64_t                 device = dos64_audio_get_default(DOS64_AUDIO_DEFAULT_INPUT);
    dos64_audio_device_info info;

    memset(&info, 0, sizeof(info));

    if(device < 0 || dos64_audio_info((unsigned)device, &info) < 0)
    {
        printf("There is no device that records.\n");
        return 1;
    }

    dos64_audio_format format = {rate, 1, 16, DOS64_AUDIO_INPUT, 0};
    int64_t            stream = dos64_audio_open(-1, &format);

    if(stream < 0)
    {
        printf("The stream did not open: error %lld.\n", (long long)-stream);
        return 1;
    }

    FILE *file = fopen(argv[1], "wb");

    if(!file)
    {
        printf("%s cannot be made.\n", argv[1]);
        dos64_audio_close(stream, 0);
        return 1;
    }

    // The header is written again at the end, when the data's size is known.
    uint8_t header[44];

    make_header(header, rate, 0);
    fwrite(header, 1, sizeof(header), file);

    printf("Recording %s from %s, %u seconds at %u Hz; a key stops it.\n", argv[1], info.name, seconds, rate);

    int16_t *tenth  = malloc(rate / 10 * sizeof(int16_t));
    uint32_t frames = 0, total = seconds * rate;
    unsigned peak = 0;

    while(tenth && frames < total && !dos64_console_status())
    {
        // Reading waits until the stream has recorded what is asked for, or some of it.
        size_t  want = (total - frames < rate / 10 ? total - frames : rate / 10) * sizeof(int16_t);
        int64_t got  = dos64_audio_read(stream, tenth, want);

        if(got <= 0) break;

        fwrite(tenth, 1, (size_t)got, file);

        // The level: the loudest sample read, as a bar of 40 characters and in decibels below the loudest of all.
        unsigned loudest = 0;

        for(int64_t i = 0; i < got / 2; i++)
        {
            unsigned level = (unsigned)abs(tenth[i]);

            if(level > loudest) loudest = level;
        }

        if(loudest > peak) peak = loudest;

        char bar[41];
        int  length = (int)(loudest * 40 / 32768);

        memset(bar, '#', (size_t)length);
        memset(bar + length, '.', (size_t)(40 - length));
        bar[40] = 0;

        frames += (uint32_t)(got / 2);
        printf("\r%5.1f s [%s] %5u", (double)frames / rate, bar, loudest);
        fflush(stdout);
    }

    if(dos64_console_status()) dos64_console_read(0);

    dos64_audio_status status;

    if(dos64_audio_get_status(stream, &status) >= 0 && status.underruns)
        printf("\nThe stream lost what did not fit %u times.", status.underruns);

    dos64_audio_close(stream, 0);

    // The header again, with the sizes.
    make_header(header, rate, frames * 2);
    fseek(file, 0, SEEK_SET);
    fwrite(header, 1, sizeof(header), file);
    fclose(file);
    free(tenth);

    printf("\n%s: %.1f seconds recorded, the loudest sample %u of 32767.\n", argv[1], (double)frames / rate, peak);

    return 0;
}