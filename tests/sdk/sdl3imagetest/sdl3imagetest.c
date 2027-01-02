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
 * @file sdl3imagetest.c
 * @brief Loads SDL_image's own test pictures for SDL 3 with the SDK's library on DOS64, and compares them with their references.
 *
 * SDL3IMG <directory> loads the pictures and animations of SDL_image's test directory, in every format the library has,
 * then writes and reads back each format it saves. SDL3IMG <directory> <picture> compares one picture with sample.bmp.
 */
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#define CHECK(condition)                                                           \
    do                                                                             \
    {                                                                              \
        if(!(condition))                                                           \
        {                                                                          \
            printf("sdl3imagetest: line %d: %s\n", __LINE__, SDL_GetError());      \
            return 1;                                                              \
        }                                                                          \
    } while(0)

// The pictures of SDL_image's own test, with the tolerances it has for those that lose detail.
static const struct
{
    const char *name, *reference;
    int         tolerance;
} pictures[] = {
    {"sample.avif", "sample.bmp", 300},  {"sample.bmp", "sample.png", 0},      {"sample.cur", "sample.bmp", 0},
    {"palette.gif", "palette.bmp", 10},  {"sample.ico", "sample.bmp", 0},      {"sample.jpg", "sample.bmp", 100},
    {"sample.pcx", "sample.bmp", 0},     {"sample.png", "sample.bmp", 0},      {"grey1.png", "grey1.bmp", 0},
    {"grey2.png", "grey2.bmp", 0},       {"grey4.png", "grey4.bmp", 0},        {"grey8.png", "grey8.bmp", 0},
    {"sample.pnm", "sample.bmp", 0},     {"sample.qoi", "sample.bmp", 0},      {"svg.svg", "svg.bmp", 100},
    {"svg-class.svg", "svg-class.bmp", 0}, {"sample.tga", "sample.bmp", 0},    {"sample.webp", "sample.bmp", 300},
    {"sample.xcf", "sample.bmp", 0},     {"sample.xpm", "sample.bmp", 0},
};

static const char *directory;

static const char *path(const char *name)
{
    static char full[260];

    snprintf(full, sizeof(full), "%s\\%s", directory, name);
    return full;
}

/** A picture as 32-bit pixels, NULL when it cannot be loaded. */
static SDL_Surface *load(const char *file)
{
    SDL_Surface *picture = IMG_Load(file);

    if(!picture) return NULL;

    SDL_Surface *pixels = SDL_ConvertSurface(picture, SDL_PIXELFORMAT_ARGB8888);

    SDL_DestroySurface(picture);
    return pixels;
}

/** Whether no pixel of @p file is further from @p reference 's than @p tolerance, as SDL's own comparison measures. */
static int same(const char *file, const char *reference, int tolerance)
{
    SDL_Surface *picture  = load(file);
    SDL_Surface *expected = load(path(reference));
    int          matches  = picture && expected && picture->w == expected->w && picture->h == expected->h;

    for(int y = 0; matches && y < picture->h; y++)
    {
        const Uint32 *a = (const Uint32 *)((const Uint8 *)picture->pixels + y * picture->pitch);
        const Uint32 *b = (const Uint32 *)((const Uint8 *)expected->pixels + y * expected->pitch);

        for(int x = 0; matches && x < picture->w; x++)
        {
            int distance = 0;

            for(int shift = 0; shift < 24; shift += 8)
            {
                const int difference = (int)(a[x] >> shift & 0xFF) - (int)(b[x] >> shift & 0xFF);

                distance += difference * difference;
            }

            matches = distance <= tolerance;
        }
    }

    SDL_DestroySurface(picture);
    SDL_DestroySurface(expected);
    return matches;
}

int main(int argc, char *argv[])
{
    if(argc < 2)
    {
        puts("SDL3IMG <directory> [picture]");
        return 2;
    }

    directory = argv[1];

    if(argc > 2)
    {
        CHECK(same(argv[2], "sample.bmp", 0));
        puts("sdl3imagetest: same picture");
        return 0;
    }

    CHECK(IMG_Version() == SDL_IMAGE_VERSION);

    int loaded = 0;

    for(size_t i = 0; i < SDL_arraysize(pictures); i++)
    {
        if(same(path(pictures[i].name), pictures[i].reference, pictures[i].tolerance))
            loaded++;
        else
            printf("sdl3imagetest: %s differs from %s: %s\n", pictures[i].name, pictures[i].reference, SDL_GetError());
    }

    CHECK(loaded == (int)SDL_arraysize(pictures));
    printf("sdl3imagetest: %d pictures\n", loaded);

    // An animation of four frames in each format that has them.
    static const char *const animations[] = {"rgbrgb.ani", "rgbrgb.png", "rgbrgb.avifs", "rgbrgb.gif", "rgbrgb.webp"};

    for(size_t i = 0; i < SDL_arraysize(animations); i++)
    {
        IMG_Animation *animation = IMG_LoadAnimation(path(animations[i]));
        const int      frames    = animation ? animation->count : 0;

        if(frames < 2) printf("sdl3imagetest: %s has %d frames: %s\n", animations[i], frames, SDL_GetError());

        CHECK(frames >= 2);

        // Written again, in the same format, it has as many. SDL_image saves an AVIF sequence under .avif alone.
        const char *type = strrchr(animations[i], '.');
        char        written[16];

        snprintf(written, sizeof(written), "ANIM%s", strcmp(type, ".avifs") == 0 ? ".avif" : type);
        CHECK(IMG_SaveAnimation(animation, written));
        IMG_FreeAnimation(animation);
        animation = IMG_LoadAnimation(written);
        CHECK(animation && animation->count == frames);
        IMG_FreeAnimation(animation);
        remove(written);
    }

    puts("sdl3imagetest: animations");

    // The lossless formats keep every pixel; the others are only read back at the same size.
    static const struct
    {
        const char *name;
        bool        exact;
    } saved[] = {{"IMGTEST.BMP", true},  {"IMGTEST.PNG", true},   {"IMGTEST.TGA", true},  {"IMGTEST.JPG", false},
                 {"IMGTEST.GIF", false}, {"IMGTEST.WEBP", false}, {"IMGTEST.AVIF", false}};

    SDL_Surface *original = load(path("sample.bmp"));

    CHECK(original);

    for(size_t i = 0; i < SDL_arraysize(saved); i++)
    {
        CHECK(IMG_Save(original, saved[i].name));

        SDL_Surface *picture = load(saved[i].name);

        CHECK(picture && picture->w == original->w && picture->h == original->h);
        SDL_DestroySurface(picture);

        if(saved[i].exact) CHECK(same(saved[i].name, "sample.bmp", 0));

        remove(saved[i].name);
    }

    SDL_DestroySurface(original);
    puts("sdl3imagetest: ok");
    return 0;
}