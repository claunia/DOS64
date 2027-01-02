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
 * @file fluidsynthtest.c
 * @brief FluidSynth on DOS64: rendering a note, playing it on the "dos64" audio driver, and a MIDI file to a file.
 *
 * Usage: fluidsynthtest soundfont [KEEP], KEEP leaving T.MID behind for the fluidsynth program; or
 * fluidsynthtest /R file, which checks that a file of raw 16-bit samples holds sound. It needs an audio device.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>

#include <fluidsynth.h>

#define CHECK(condition)                                           \
    do                                                             \
    {                                                              \
        if(!(condition))                                           \
        {                                                          \
            printf("fluidsynthtest: line %d: %s\n", __LINE__, #condition); \
            exit(1);                                               \
        }                                                          \
    } while(0)

/** A MIDI file of one second: middle C on the first channel. */
static const unsigned char midi[] = {'M',  'T',  'h',  'd',  0,    0,    0,    6,    0,    0,    0,    1,
                                     0,    96,   'M',  'T',  'r',  'k',  0,    0,    0,    13,   0,    0x90,
                                     60,   100,  0x81, 0x40, 0x80, 60,   0,    0,    0xFF, 0x2F, 0};

static long frames_played;

static int peak_of(const short *samples, size_t count)
{
    int peak = 0;

    for(size_t i = 0; i < count; i++)
    {
        if(abs(samples[i]) > peak) peak = abs(samples[i]);
    }

    return peak;
}

/** The peak of a file of raw samples, and how many it holds. */
static int file_peak(const char *path, size_t *count)
{
    static short samples[4096];
    FILE        *file = fopen(path, "rb");
    int          peak = 0;
    size_t       got;

    CHECK(file);
    *count = 0;

    while((got = fread(samples, sizeof(short), 4096, file)) > 0)
    {
        int block = peak_of(samples, got);

        if(block > peak) peak = block;
        *count += got;
    }

    fclose(file);

    return peak;
}

/** The sound of a program's own audio callback, counted. */
static int callback(void *data, int len, int nfx, float *fx[], int nout, float *out[])
{
    (void)nfx;
    (void)fx;
    (void)nout;
    frames_played += len;

    return fluid_synth_write_float(data, len, out[0], 0, 1, out[1], 0, 1);
}

static void sleep_milliseconds(int milliseconds)
{
    struct timespec time = {milliseconds / 1000, milliseconds % 1000 * 1000000L};

    thrd_sleep(&time, NULL);
}

int main(int argc, char **argv)
{
    static short samples[44100 * 2];
    size_t       count;

    CHECK(argc >= 2);

    if(!strcmp(argv[1], "/R"))
    {
        CHECK(argc == 3);
        CHECK(file_peak(argv[2], &count) > 500);
        CHECK(count >= 44100);
        printf("fluidsynthtest: sound\n");

        return 0;
    }

    CHECK(!strcmp(fluid_version_str(), "2.6.4"));

    fluid_settings_t *settings = new_fluid_settings();

    CHECK(settings);
    CHECK(fluid_settings_str_equal(settings, "audio.driver", "dos64"));

    fluid_synth_t *synth = new_fluid_synth(settings);

    CHECK(synth);
    CHECK(fluid_is_soundfont(argv[1]));
    CHECK(fluid_synth_sfload(synth, argv[1], 1) != FLUID_FAILED);

    /* a note, rendered */
    CHECK(fluid_synth_noteon(synth, 0, 60, 100) == FLUID_OK);
    CHECK(fluid_synth_write_s16(synth, 44100, samples, 0, 2, samples, 1, 2) == FLUID_OK);
    CHECK(peak_of(samples, 44100 * 2) > 500);
    CHECK(fluid_synth_get_active_voice_count(synth) > 0);

    /* played by the driver's thread while this one sleeps */
    fluid_audio_driver_t *driver = new_fluid_audio_driver(settings, synth);

    CHECK(driver);
    sleep_milliseconds(500);
    delete_fluid_audio_driver(driver);

    /* and by a callback's: about a second of sound in a second */
    driver = new_fluid_audio_driver2(settings, callback, synth);
    CHECK(driver);
    sleep_milliseconds(1000);
    delete_fluid_audio_driver(driver);
    CHECK(frames_played > 30000 && frames_played < 66000);
    CHECK(fluid_synth_noteoff(synth, 0, 60) == FLUID_OK);

    /* a MIDI file, rendered to a file as fast as it goes */
    FILE *file = fopen("T.MID", "wb");

    CHECK(file);
    CHECK(fwrite(midi, 1, sizeof(midi), file) == sizeof(midi));
    CHECK(fclose(file) == 0);
    CHECK(fluid_is_midifile("T.MID"));

    CHECK(fluid_settings_setstr(settings, "player.timing-source", "sample") == FLUID_OK);
    CHECK(fluid_settings_setint(settings, "synth.lock-memory", 0) == FLUID_OK);
    CHECK(fluid_settings_setstr(settings, "audio.file.name", "T.RAW") == FLUID_OK);
    CHECK(fluid_settings_setstr(settings, "audio.file.type", "raw") == FLUID_OK);

    fluid_player_t *player = new_fluid_player(synth);

    CHECK(player);
    CHECK(fluid_player_add(player, "T.MID") == FLUID_OK);
    CHECK(fluid_player_play(player) == FLUID_OK);

    fluid_file_renderer_t *renderer = new_fluid_file_renderer(synth);

    CHECK(renderer);

    while(fluid_player_get_status(player) == FLUID_PLAYER_PLAYING)
    {
        CHECK(fluid_file_renderer_process_block(renderer) == FLUID_OK);
    }

    delete_fluid_file_renderer(renderer);
    delete_fluid_player(player);
    CHECK(file_peak("T.RAW", &count) > 500);
    CHECK(count >= 44100);

    delete_fluid_synth(synth);
    delete_fluid_settings(settings);
    remove("T.RAW");

    if(argc < 3) remove("T.MID");

    printf("fluidsynthtest: ok\n");

    return 0;
}