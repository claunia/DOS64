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
 * @file drtest.c
 * @brief Checks the SDK's dr_libs: a WAV file written and read back, and a FLAC and an MP3 file decoded.
 */

#define DR_FLAC_IMPLEMENTATION
#define DR_MP3_IMPLEMENTATION
#define DR_WAV_IMPLEMENTATION
#include <dr_flac.h>
#include <dr_mp3.h>
#include <dr_wav.h>
#include <stdio.h>
#include <stdlib.h>

#include "tones.h"

#define CHECK(condition)                                           \
    do                                                             \
    {                                                              \
        if(!(condition))                                           \
        {                                                          \
            printf("drtest: line %d: %s\n", __LINE__, #condition); \
            exit(1);                                               \
        }                                                          \
    } while(0)

#define FRAMES 10000

static drwav_int16 sample_of(int at)
{
    return (drwav_int16)(at % 400 * 100 - 20000);
}

static void put_file(const char *name, const unsigned char *data, size_t bytes)
{
    FILE *file = fopen(name, "wb");

    CHECK(file != NULL && fwrite(data, 1, bytes, file) == bytes && fclose(file) == 0);
}

/* FFmpeg's sine is an eighth of full scale, whose mean square is 1/128. */
static void check_level(const drwav_int16 *samples, size_t count)
{
    double sum = 0;

    for(size_t i = 0; i < count; i++)
        sum += (samples[i] / 32768.0) * (samples[i] / 32768.0);

    CHECK(count >= 700 && sum / count > 0.006 && sum / count < 0.009);
}

static void check_wav(void)
{
    static drwav_int16 written[FRAMES], got[FRAMES];
    drwav_data_format  format = {drwav_container_riff, DR_WAVE_FORMAT_PCM, 1, 8000, 16};
    drwav              wav;
    drwav_uint64       cursor = 0;

    for(int i = 0; i < FRAMES; i++)
        written[i] = sample_of(i);

    CHECK(drwav_init_file_write(&wav, "DR.WAV", &format, NULL));
    CHECK(drwav_write_pcm_frames(&wav, FRAMES, written) == FRAMES);
    CHECK(drwav_uninit(&wav) == DRWAV_SUCCESS);

    /* A wide name too, which is turned into the UTF-8 that DOS64 takes. */
    CHECK(drwav_init_file_w(&wav, L"DR.WAV", NULL));
    CHECK(wav.totalPCMFrameCount == FRAMES && wav.channels == 1 && wav.sampleRate == 8000);
    CHECK(drwav_read_pcm_frames_s16(&wav, FRAMES, got) == FRAMES && memcmp(got, written, sizeof(got)) == 0);
    CHECK(drwav_seek_to_pcm_frame(&wav, 1234) && drwav_get_cursor_in_pcm_frames(&wav, &cursor) == DRWAV_SUCCESS);
    CHECK(cursor == 1234 && drwav_read_pcm_frames_s16(&wav, 1, got) == 1 && got[0] == sample_of(1234));
    drwav_uninit(&wav);
    CHECK(remove("DR.WAV") == 0);
}

static void check_flac(void)
{
    unsigned int  channels, rate;
    drflac_uint64 count;
    drwav_int16  *samples;

    put_file("DR.FLA", tone_flac, sizeof(tone_flac));
    samples = drflac_open_file_and_read_pcm_frames_s16("DR.FLA", &channels, &rate, &count, NULL);
    CHECK(samples != NULL && channels == 1 && rate == 8000 && count == 800);
    check_level(samples, (size_t)count);

    drflac     *flac = drflac_open_file("DR.FLA", NULL);
    drwav_int16 one;

    CHECK(flac != NULL && drflac_seek_to_pcm_frame(flac, 500));
    CHECK(drflac_read_pcm_frames_s16(flac, 1, &one) == 1 && one == samples[500]);
    drflac_close(flac);
    drflac_free(samples, NULL);
    CHECK(remove("DR.FLA") == 0);
}

static void check_mp3(void)
{
    drmp3_config  config;
    drmp3_uint64  count;
    drwav_int16  *samples;

    put_file("DR.MP3", tone_mp3, sizeof(tone_mp3));
    samples = drmp3_open_file_and_read_pcm_frames_s16("DR.MP3", &config, &count, NULL);
    CHECK(samples != NULL && config.channels == 1 && config.sampleRate == 8000);
    /* The coder's delay and padding are around the sound. */
    CHECK(count >= 800 && count < 3000);

    drwav_int16 peak = 0;

    for(drmp3_uint64 i = 0; i < count; i++)
        peak = samples[i] > peak ? samples[i] : peak;

    CHECK(peak > 3000 && peak < 5500);
    drmp3_free(samples, NULL);
    CHECK(remove("DR.MP3") == 0);
}

int main(void)
{
    check_wav();
    check_flac();
    check_mp3();
    puts("drtest: ok");
    return 0;
}