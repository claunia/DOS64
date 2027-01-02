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
 * @file sdl2mixertest.c
 * @brief Decodes and plays sounds with the SDK's SDL_mixer on DOS64, in every format it has.
 *
 * SDL2MIX <directory> <soundfont> decodes the directory's one-second tones and its module, synthesizes a MIDI file of
 * its own with Timidity, from an instrument it writes under the directory, and with FluidSynth, from the SoundFont, and
 * plays a sound and a piece of music. Both paths must be full ones, with their drive letters.
 */
#include <stdio.h>
#include <string.h>

#include <dos64.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_mixer.h>

#define CHECK(condition)                                                           \
    do                                                                             \
    {                                                                              \
        if(!(condition))                                                           \
        {                                                                          \
            printf("sdl2mixertest: line %d: %s\n", __LINE__, SDL_GetError());      \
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

static void put(SDL_RWops *file, const void *bytes, size_t count)
{
    SDL_RWwrite(file, bytes, 1, count);
}

static void zeroes(SDL_RWops *file, int count)
{
    while(count--) SDL_WriteU8(file, 0);
}

/** A Gravis UltraSound patch of one looped 16-bit sample: a square wave of 400 Hz. */
static int write_patch(const char *name)
{
    SDL_RWops *file = SDL_RWFromFile(name, "wb");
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
    SDL_WriteLE32(file, length);     // Its length, loop's start and loop's end.
    SDL_WriteLE32(file, 0);
    SDL_WriteLE32(file, length);
    SDL_WriteLE16(file, RATE);
    SDL_WriteLE32(file, 8000);       // Its lowest, highest and own note, in thousandths of a Hz.
    SDL_WriteLE32(file, 12544000);
    SDL_WriteLE32(file, 400000);
    zeroes(file, 2);
    SDL_WriteU8(file, 7);            // The middle.
    zeroes(file, 18);                // No envelope, tremolo or vibrato.
    SDL_WriteU8(file, 0x01 | 0x04);  // 16 bits, looping.
    zeroes(file, 40);

    for(int i = 0; i < length / 2; i++) SDL_WriteLE16(file, (Uint16)(i % period < period / 2 ? 8000 : -8000));

    return SDL_RWclose(file) == 0;
}

static int write_file(const char *name, const void *bytes, size_t count)
{
    SDL_RWops *file = SDL_RWFromFile(name, "wb");

    if(!file) return 0;

    put(file, bytes, count);
    return SDL_RWclose(file) == 0;
}

/** Whether @p chunk has sound in it, and lasts @p seconds, give or take a fifth; any length when 0. */
static int sounds(const Mix_Chunk *chunk, double seconds)
{
    const Sint16 *samples = (const Sint16 *)chunk->abuf;
    int           peak    = 0;

    for(Uint32 i = 0; i < chunk->alen / 2; i++)
        if(SDL_abs(samples[i]) > peak) peak = SDL_abs(samples[i]);

    const double length = (double)chunk->alen / (RATE * 4);

    if(peak > 500 && (seconds == 0 || (length > seconds * 0.8 && length < seconds * 1.2))) return 1;

    printf("sdl2mixertest: %.2f seconds, the loudest sample %d\n", length, peak);
    return 0;
}

static int decodes(const char *file, double seconds)
{
    Mix_Chunk *chunk = Mix_LoadWAV(path(file));
    const int  good  = chunk && sounds(chunk, seconds);

    if(!good) printf("sdl2mixertest: %s: %s\n", file, Mix_GetError());

    Mix_FreeChunk(chunk);
    return good;
}

int main(int argc, char *argv[])
{
    if(argc != 3)
    {
        puts("SDL2MIX <directory> <soundfont>");
        return 2;
    }

    directory = argv[1];

    const int wanted = MIX_INIT_FLAC | MIX_INIT_MOD | MIX_INIT_MP3 | MIX_INIT_OGG | MIX_INIT_MID | MIX_INIT_OPUS;

    CHECK(SDL_Init(SDL_INIT_AUDIO) == 0);
    CHECK((Mix_Init(wanted) & wanted) == wanted);
    CHECK(Mix_OpenAudioDevice(RATE, AUDIO_S16SYS, 2, 1024, NULL, 0) == 0);
    CHECK(Mix_Linked_Version()->major == SDL_MIXER_MAJOR_VERSION);

    static const char *const tones[] = {"TONE.WAV", "TONE.AIF", "TONE.VOC", "TONE.OGG", "TONE.OPU",
                                        "TONE.FLA", "TONE.MP3"};

    for(size_t i = 0; i < SDL_arraysize(tones); i++) CHECK(decodes(tones[i], 1.0));

    CHECK(decodes("TEST.XM", 0));
    puts("sdl2mixertest: decoded");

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

    // With no SoundFont, FluidSynth cannot play it, and Timidity does.
    CHECK(Mix_SetTimidityCfg(path("TIMI.CFG")));
    CHECK(decodes("NOTE.MID", 0));
    puts("sdl2mixertest: timidity");

    CHECK(Mix_SetSoundFonts(argv[2]));
    CHECK(decodes("NOTE.MID", 0));
    puts("sdl2mixertest: fluidsynth");

    Mix_Chunk *chunk = Mix_LoadWAV(path("TONE.WAV"));

    CHECK(chunk);

    const int channel = Mix_PlayChannel(-1, chunk, 0);

    CHECK(channel >= 0);

    Uint32 start = SDL_GetTicks();

    while(Mix_Playing(channel) && SDL_GetTicks() - start < 5000) SDL_Delay(10);

    CHECK(!Mix_Playing(channel) && SDL_GetTicks() - start > 700);
    Mix_FreeChunk(chunk);

    Mix_Music *music = Mix_LoadMUS(path("TONE.OGG"));

    CHECK(music && Mix_GetMusicType(music) == MUS_OGG && Mix_PlayMusic(music, 0) == 0);
    start = SDL_GetTicks();

    while(Mix_PlayingMusic() && SDL_GetTicks() - start < 5000) SDL_Delay(10);

    CHECK(!Mix_PlayingMusic() && SDL_GetTicks() - start > 700);
    Mix_FreeMusic(music);

    Mix_CloseAudio();
    Mix_Quit();
    SDL_Quit();
    puts("sdl2mixertest: ok");
    return 0;
}