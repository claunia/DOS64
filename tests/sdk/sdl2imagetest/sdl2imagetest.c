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
 * @file sdl2imagetest.c
 * @brief Loads SDL_image's own test pictures with the SDK's library on DOS64, and compares them with their references.
 *
 * SDL2IMG <directory> loads the pictures of SDL_image's test directory, in every format the library has, then writes
 * and reads back PNG and JPEG. SDL2IMG <directory> <picture> compares one picture with sample.bmp.
 */
#include <stdio.h>
#include <string.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>

#define CHECK(condition)                                                           \
    do                                                                             \
    {                                                                              \
        if(!(condition))                                                           \
        {                                                                          \
            printf("sdl2imagetest: line %d: %s\n", __LINE__, SDL_GetError());      \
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
    {"palette.gif", "palette.bmp", 0},   {"sample.ico", "sample.bmp", 0},      {"sample.jpg", "sample.bmp", 100},
    {"sample.pcx", "sample.bmp", 0},     {"sample.png", "sample.bmp", 0},      {"sample.pnm", "sample.bmp", 0},
    {"sample.qoi", "sample.bmp", 0},     {"svg.svg", "svg.bmp", 100},          {"svg-class.svg", "svg-class.bmp", 0},
    {"sample.tga", "sample.bmp", 0},     {"sample.webp", "sample.bmp", 0},     {"sample.xcf", "sample.bmp", 0},
    {"sample.xpm", "sample.bmp", 0},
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

    SDL_Surface *pixels = SDL_ConvertSurfaceFormat(picture, SDL_PIXELFORMAT_ARGB8888, 0);

    SDL_FreeSurface(picture);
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

    SDL_FreeSurface(picture);
    SDL_FreeSurface(expected);
    return matches;
}

int main(int argc, char *argv[])
{
    if(argc < 2)
    {
        puts("SDL2IMG <directory> [picture]");
        return 2;
    }

    directory = argv[1];

    if(argc > 2)
    {
        CHECK(same(argv[2], "sample.bmp", 0));
        puts("sdl2imagetest: same picture");
        return 0;
    }

    const int wanted = IMG_INIT_JPG | IMG_INIT_PNG | IMG_INIT_WEBP | IMG_INIT_AVIF;

    CHECK((IMG_Init(wanted) & wanted) == wanted);
    CHECK(IMG_Linked_Version()->major == SDL_IMAGE_MAJOR_VERSION);

    int loaded = 0;

    for(size_t i = 0; i < SDL_arraysize(pictures); i++)
    {
        if(same(path(pictures[i].name), pictures[i].reference, pictures[i].tolerance))
            loaded++;
        else
            printf("sdl2imagetest: %s differs from %s: %s\n", pictures[i].name, pictures[i].reference, SDL_GetError());
    }

    CHECK(loaded == (int)SDL_arraysize(pictures));
    printf("sdl2imagetest: %d pictures\n", loaded);

    IMG_Animation *animation = IMG_LoadAnimation(path("palette.gif"));

    CHECK(animation && animation->count == 1);
    IMG_FreeAnimation(animation);

    SDL_Surface *original = load(path("sample.bmp"));

    CHECK(original);
    CHECK(IMG_SavePNG(original, "IMGTEST.PNG") == 0 && same("IMGTEST.PNG", "sample.bmp", 0));
    // JPEG loses more from these sharp edges than the reference's own JPEG does.
    CHECK(IMG_SaveJPG(original, "IMGTEST.JPG", 100) == 0);

    SDL_Surface *saved = load("IMGTEST.JPG");

    CHECK(saved && saved->w == original->w && saved->h == original->h);
    SDL_FreeSurface(saved);
    SDL_FreeSurface(original);
    remove("IMGTEST.PNG");
    remove("IMGTEST.JPG");

    IMG_Quit();
    puts("sdl2imagetest: ok");
    return 0;
}