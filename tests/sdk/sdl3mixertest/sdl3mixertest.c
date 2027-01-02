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
 * @file sdl3mixertest.c
 * @brief Decodes and plays sounds with the SDK's SDL_mixer for SDL 3 on DOS64, in every format it has.
 *
 * SDL3MIX <directory> <soundfont> decodes the directory's one-second tones and its module, synthesizes a MIDI file of
 * its own with Timidity, from an instrument it writes under the directory, and with FluidSynth, from the SoundFont, and
 * plays a sound on the sound card. Both paths must be full ones, with their drive letters.
 */
#include <stdio.h>
#include <string.h>

#include <dos64.h>

#include <SDL3/SDL.h>
#include <SDL3_mixer/SDL_mixer.h>

// SDL_mixer names this property in a header of its own alone.
#define SOUNDFONT_PATH "SDL_mixer.decoder.fluidsynth.soundfont_path"

#define CHECK(condition)                                                           \
    do                                                                             \
    {                                                                              \
        if(!(condition))                                                           \
        {                                                                          \
            printf("sdl3mixertest: line %d: %s\n", __LINE__, SDL_GetError());      \
            return 1;                                                              \
        }                                                                          \
    } while(0)

#define RATE 44100

static const char *directory;

static const char *path(const char *name)
{
    static char full[260];

    snprintf(full, sizeof(full), "%s\\%s", directory, name);
    return full;
}

static void put(SDL_IOStream *file, const void *bytes, size_t count)
{
    SDL_WriteIO(file, bytes, count);
}

static void zeroes(SDL_IOStream *file, int count)
{
    while(count--) SDL_WriteU8(file, 0);
}

/** A Gravis UltraSound patch of one looped 16-bit sample: a square wave of 400 Hz. */
static int write_patch(const char *name)
{
    SDL_IOStream *file = SDL_IOFromFile(name, "wb");
    const int  period = RATE / 400, length = period * 20 * 2;  // In bytes.

    if(!file) return 0;

    // The header, with one instrument, one layer and one sample at the offsets Timidity reads.
    put(file, "GF1PATCH110\0ID#000002", 22);
    zeroes(file, 82 - 22);
    SDL_WriteU8(file, 1);
    zeroes(file, 151 - 83);
    SDL_WriteU8(file, 1);
    zeroes(file, 198 - 152);
    SDL_WriteU8(file, 1);
    zeroes(file, 239 - 199);

    zeroes(file, 8);                 // The sample's name and fractions.
    SDL_WriteU32LE(file, length);     // Its length, loop's start and loop's end.
    SDL_WriteU32LE(file, 0);
    SDL_WriteU32LE(file, length);
    SDL_WriteU16LE(file, RATE);
    SDL_WriteU32LE(file, 8000);       // Its lowest, highest and own note, in thousandths of a Hz.
    SDL_WriteU32LE(file, 12544000);
    SDL_WriteU32LE(file, 400000);
    zeroes(file, 2);
    SDL_WriteU8(file, 7);            // The middle.
    zeroes(file, 18);                // No envelope, tremolo or vibrato.
    SDL_WriteU8(file, 0x01 | 0x04);  // 16 bits, looping.
    zeroes(file, 40);

    for(int i = 0; i < length / 2; i++) SDL_WriteU16LE(file, (Uint16)(i % period < period / 2 ? 8000 : -8000));

    return SDL_CloseIO(file);
}

static int write_file(const char *name, const void *bytes, size_t count)
{
    SDL_IOStream *file = SDL_IOFromFile(name, "wb");

    if(!file) return 0;

    put(file, bytes, count);
    return SDL_CloseIO(file);
}

/**
 * Decodes a file and says whether it has sound in it and lasts @p seconds, give or take a fifth; any length when 0.
 * @p decoder names the decoder that must take it and @p soundfont is FluidSynth's, each NULL when not asked for.
 */
static int decodes(const char *file, double seconds, const char *decoder, const char *soundfont)
{
    const SDL_AudioSpec    wanted = {SDL_AUDIO_S16, 2, RATE};
    const SDL_PropertiesID props  = SDL_CreateProperties();

    if(decoder) SDL_SetStringProperty(props, MIX_PROP_AUDIO_DECODER_STRING, decoder);
    if(soundfont) SDL_SetStringProperty(props, SOUNDFONT_PATH, soundfont);

    MIX_AudioDecoder *source = MIX_CreateAudioDecoder(path(file), props);
    static Sint16     samples[4096];
    Uint64            bytes = 0;
    int               peak = 0, got;

    SDL_DestroyProperties(props);

    // A module may go on for long: a minute of it is enough.
    while(source && bytes < (Uint64)RATE * 4 * 60 &&
          (got = MIX_DecodeAudio(source, samples, sizeof(samples), &wanted)) > 0)
    {
        for(int i = 0; i < got / 2; i++)
            if(SDL_abs(samples[i]) > peak) peak = SDL_abs(samples[i]);

        bytes += (Uint64)got;
    }

    MIX_DestroyAudioDecoder(source);

    const double length = (double)bytes / (RATE * 4);

    if(source && peak > 500 && (seconds == 0 || (length > seconds * 0.8 && length < seconds * 1.2))) return 1;

    printf("sdl3mixertest: %s: %.2f seconds, the loudest sample %d: %s\n", file, length, peak, SDL_GetError());
    return 0;
}

int main(int argc, char *argv[])
{
    if(argc != 3)
    {
        puts("SDL3MIX <directory> <soundfont>");
        return 2;
    }

    directory = argv[1];

    // A note of a second: tempo 120, 96 ticks a beat.
    static const Uint8 midi[] = {'M',  'T',  'h',  'd',  0,    0,    0,    6,    0,    0,    0,    1,    0,    96,
                                 'M',  'T',  'r',  'k',  0,    0,    0,    13,   0,    0x90, 60,   100,  0x81, 0x40,
                                 0x80, 60,   0,    0,    0xFF, 0x2F, 0};
    char               config[600], patches[280];

    snprintf(patches, sizeof(patches), "%s", path("PATCHES"));
    dos64_mkdir(patches);
    snprintf(config, sizeof(config), "dir %s\nbank 0\n0 square.pat\n", patches);
    CHECK(write_patch(path("PATCHES\\SQUARE.PAT")));
    CHECK(write_file(path("TIMI.CFG"), config, strlen(config)));
    CHECK(write_file(path("NOTE.MID"), midi, sizeof(midi)));

    // Timidity reads its configuration when SDL_mixer starts.
    SDL_setenv_unsafe("TIMIDITY_CFG", path("TIMI.CFG"), 1);

    CHECK(SDL_Init(SDL_INIT_AUDIO));
    CHECK(MIX_Init());
    CHECK(MIX_Version() == SDL_MIXER_VERSION);

    static const char *const tones[] = {"TONE.WAV", "TONE.AIF", "TONE.VOC", "TONE.OGG", "TONE.OPU",
                                        "TONE.FLA", "TONE.MP3"};

    for(size_t i = 0; i < SDL_arraysize(tones); i++) CHECK(decodes(tones[i], 1.0, NULL, NULL));

    CHECK(decodes("TEST.XM", 0, NULL, NULL));
    puts("sdl3mixertest: decoded");

    CHECK(decodes("NOTE.MID", 0, "TIMIDITY", NULL));
    puts("sdl3mixertest: timidity");

    CHECK(decodes("NOTE.MID", 0, "FLUIDSYNTH", argv[2]));
    puts("sdl3mixertest: fluidsynth");

    MIX_Mixer *mixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, NULL);

    CHECK(mixer);

    MIX_Audio *audio = MIX_LoadAudio(mixer, path("TONE.OGG"), false);
    MIX_Track *track = MIX_CreateTrack(mixer);

    CHECK(audio && track && MIX_SetTrackAudio(track, audio) && MIX_PlayTrack(track, 0));

    const Uint64 start = SDL_GetTicks();

    while(MIX_TrackPlaying(track) && SDL_GetTicks() - start < 5000) SDL_Delay(10);

    CHECK(!MIX_TrackPlaying(track) && SDL_GetTicks() - start > 700);

    MIX_DestroyTrack(track);
    MIX_DestroyAudio(audio);
    MIX_DestroyMixer(mixer);
    MIX_Quit();
    SDL_Quit();
    puts("sdl3mixertest: ok");
    return 0;
}