// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file wavplay.c
 * @brief A WAV file played through an audio stream: its RIFF chunks read, a stream opened in the file's own format,
 * which the kernel converts to the device's, and fed from the file, the time played shown from the stream's status.
 *
 * WAVPLAY file.wav plays it on the default device; a key stops it. It takes PCM files of 8 or 16 bits, mono or
 * stereo, from 4000 to 192000 Hz, as WAVREC writes them.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <dos64.h>

/** Reads a little-endian number of @p bytes bytes from @p p, as RIFF writes them. */
static uint32_t little(const uint8_t *p, int bytes)
{
    uint32_t value = 0;

    for(int i = bytes - 1; i >= 0; i--) value = value << 8 | p[i];

    return value;
}

int main(int argc, char **argv)
{
    if(argc < 2)
    {
        printf("WAVPLAY file.wav\n");
        return 1;
    }

    FILE *file = fopen(argv[1], "rb");

    if(!file)
    {
        printf("%s cannot be opened.\n", argv[1]);
        return 1;
    }

    // A WAV file is a RIFF file of the form WAVE: its "fmt " chunk says the format, its "data" chunk holds the
    // samples, and other chunks, which the program steps over, may come between them.
    uint8_t  header[12], chunk[8], fmt[16];
    uint32_t data_bytes = 0;
    int      have_fmt = 0, have_data = 0;

    if(fread(header, 1, 12, file) != 12 || memcmp(header, "RIFF", 4) || memcmp(header + 8, "WAVE", 4))
    {
        printf("%s is not a WAV file.\n", argv[1]);
        fclose(file);
        return 1;
    }

    while(!have_data && fread(chunk, 1, 8, file) == 8)
    {
        uint32_t size = little(chunk + 4, 4);

        if(!memcmp(chunk, "fmt ", 4) && size >= 16)
        {
            if(fread(fmt, 1, 16, file) != 16) break;

            have_fmt = 1;
            size -= 16;
        }
        else if(!memcmp(chunk, "data", 4))
        {
            data_bytes = size;
            have_data  = 1;
            break;
        }

        // Chunks are padded to an even size.
        fseek(file, (long)(size + (size & 1)), SEEK_CUR);
    }

    unsigned tag = little(fmt, 2), channels = little(fmt + 2, 2), rate = little(fmt + 4, 4), bits = little(fmt + 14, 2);

    if(!have_fmt || !have_data || tag != 1 || (channels != 1 && channels != 2) || (bits != 8 && bits != 16))
    {
        printf("%s is not a WAV file of PCM samples of 8 or 16 bits, mono or stereo.\n", argv[1]);
        fclose(file);
        return 1;
    }

    unsigned frame   = channels * bits / 8;
    double   seconds = (double)data_bytes / frame / rate;

    printf("%s: %u Hz, %u-bit %s, %.1f seconds\n", argv[1], rate, bits, channels == 2 ? "stereo" : "mono", seconds);

    // The stream takes the file's format as it is: 8-bit samples unsigned and 16-bit signed, as in WAV files.
    dos64_audio_format format = {rate, (uint8_t)channels, (uint8_t)bits, 0, 0};
    int64_t            stream = dos64_audio_open(-1, &format);

    if(stream < 0)
    {
        printf("The stream did not open: error %lld.\n", (long long)-stream);
        fclose(file);
        return 1;
    }

    // The device's rate, which the stream's status counts its frames in.
    dos64_audio_device_info info;
    int64_t                 device = dos64_audio_get_default(DOS64_AUDIO_DEFAULT_OUTPUT);

    memset(&info, 0, sizeof(info));

    if(device < 0 || dos64_audio_info((unsigned)device, &info) < 0 || !info.rate) info.rate = rate;

    static uint8_t buffer[16384];
    uint32_t       left    = data_bytes;
    int            stopped = 0, shown = -1;

    while(left && !stopped)
    {
        size_t want = left < sizeof(buffer) ? left : sizeof(buffer);

        want -= want % frame;

        size_t got = fread(buffer, 1, want, file);

        if(!got) break;

        // Writing waits while the stream is full, so the file is read as fast as it plays.
        dos64_audio_write(stream, buffer, got);
        left -= (uint32_t)got;

        dos64_audio_status status;

        if(dos64_audio_get_status(stream, &status) >= 0 && (int)(status.frames / info.rate) != shown)
        {
            shown = (int)(status.frames / info.rate);
            printf("\rPlayed %d of %.0f seconds", shown, seconds);
            fflush(stdout);
        }

        stopped = (int)dos64_console_status();
    }

    // Stopped by a key, the stream drops what it holds; else it plays to the end before it closes.
    if(stopped) dos64_console_read(0);

    dos64_audio_close(stream, stopped ? 0 : DOS64_AUDIO_CLOSE_DRAIN);
    printf("\r%s after %.1f seconds.\n", stopped ? "Stopped" : "Played to the end",
           (double)(data_bytes - left) / frame / rate);
    fclose(file);

    return 0;
}