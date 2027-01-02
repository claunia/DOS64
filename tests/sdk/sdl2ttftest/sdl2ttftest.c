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
 * @file sdl2ttftest.c
 * @brief Draws text with the SDK's SDL_ttf for SDL 2 on DOS64.
 *
 * SDL2TTF <font> takes Arimo Regular, which has Latin and Hebrew letters and kerns its pairs.
 */
#include <stdio.h>
#include <string.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#define CHECK(condition)                                                           \
    do                                                                             \
    {                                                                              \
        if(!(condition))                                                           \
        {                                                                          \
            printf("sdl2ttftest: line %d: %s\n", __LINE__, SDL_GetError());        \
            return 1;                                                              \
        }                                                                          \
    } while(0)

static const SDL_Color black = {0, 0, 0, 255};
static const SDL_Color white = {255, 255, 255, 255};

static int width(TTF_Font *font, const char *text)
{
    int w = 0;

    return TTF_SizeUTF8(font, text, &w, NULL) == 0 ? w : -1;
}

// The pixels of a picture that are darker than grey, once it lies on white.
static int ink(SDL_Surface *text)
{
    SDL_Surface *page  = SDL_CreateRGBSurfaceWithFormat(0, text->w, text->h, 32, SDL_PIXELFORMAT_ARGB8888);
    int          count = 0;

    if(!page || SDL_FillRect(page, NULL, 0xFFFFFFFF) || SDL_BlitSurface(text, NULL, page, NULL)) return -1;

    for(int y = 0; y < page->h; y++)
        for(int x = 0; x < page->w; x++)
            if((((const Uint32 *)((const Uint8 *)page->pixels + (size_t)y * page->pitch))[x] & 0xFF) < 128) count++;

    SDL_FreeSurface(page);
    return count;
}

static int same(const SDL_Surface *one, const SDL_Surface *other)
{
    if(one->w != other->w || one->h != other->h) return 0;

    for(int y = 0; y < one->h; y++)
        if(memcmp((const Uint8 *)one->pixels + (size_t)y * one->pitch,
                  (const Uint8 *)other->pixels + (size_t)y * other->pitch,
                  (size_t)one->w * one->format->BytesPerPixel))
            return 0;

    return 1;
}

static int fonts(TTF_Font *font)
{
    int major = 0, minor = 0, patch = 0;

    TTF_GetFreeTypeVersion(&major, &minor, &patch);
    CHECK(major == 2 && minor == 15);
    TTF_GetHarfBuzzVersion(&major, &minor, &patch);
    CHECK(major == 15 && minor == 2);
    CHECK(strcmp(TTF_FontFaceFamilyName(font), "Arimo") == 0);
    CHECK(TTF_FontHeight(font) >= 32 && TTF_FontAscent(font) > 0 && TTF_FontDescent(font) < 0);
    CHECK(TTF_GlyphIsProvided32(font, 0x5D0) && !TTF_GlyphIsProvided32(font, 0x4E00));
    return 0;
}

static int shaping(TTF_Font *font)
{
    // Kerning brings A and V together.
    const int kerned = width(font, "AVAVAV");

    TTF_SetFontKerning(font, 0);
    CHECK(kerned > 0 && kerned < width(font, "AVAVAV"));
    TTF_SetFontKerning(font, 1);

    // HarfBuzz composes a letter and a combining accent into the accented letter.
    SDL_Surface *composed = TTF_RenderUTF8_Blended(font, "caf\xC3\xA9", black);
    SDL_Surface *combined = TTF_RenderUTF8_Blended(font, "cafe\xCC\x81", black);

    CHECK(composed && combined && same(composed, combined));
    SDL_FreeSurface(composed);
    SDL_FreeSurface(combined);

    // Hebrew runs from right to left: two letters drawn so are the other two, swapped, drawn from left to right.
    SDL_Surface *swapped = TTF_RenderUTF8_Blended(font, "\xD7\x91\xD7\x90", black);

    CHECK(TTF_SetFontScriptName(font, "Hebr") == 0 && TTF_SetFontDirection(font, TTF_DIRECTION_RTL) == 0);

    SDL_Surface *hebrew = TTF_RenderUTF8_Blended(font, "\xD7\x90\xD7\x91", black);

    CHECK(swapped && hebrew && same(swapped, hebrew));
    CHECK(TTF_SetFontScriptName(font, "Latn") == 0 && TTF_SetFontDirection(font, TTF_DIRECTION_LTR) == 0);
    SDL_FreeSurface(swapped);
    SDL_FreeSurface(hebrew);
    return 0;
}

static int rendering(TTF_Font *font)
{
    SDL_Surface *solid   = TTF_RenderUTF8_Solid(font, "DOS64", black);
    SDL_Surface *shaded  = TTF_RenderUTF8_Shaded(font, "DOS64", black, white);
    SDL_Surface *blended = TTF_RenderUTF8_Blended(font, "DOS64", black);

    CHECK(solid && shaded && blended);

    const int plain = ink(blended);

    CHECK(ink(solid) > 100 && ink(shaded) > 100 && plain > 100);

    TTF_SetFontStyle(font, TTF_STYLE_BOLD);

    SDL_Surface *bold = TTF_RenderUTF8_Blended(font, "DOS64", black);

    CHECK(bold && ink(bold) > plain);
    TTF_SetFontStyle(font, TTF_STYLE_UNDERLINE);

    SDL_Surface *underlined = TTF_RenderUTF8_Blended(font, "DOS64", black);

    CHECK(underlined && ink(underlined) > plain);
    TTF_SetFontStyle(font, TTF_STYLE_NORMAL);
    TTF_SetFontOutline(font, 2);

    SDL_Surface *outlined = TTF_RenderUTF8_Blended(font, "DOS64", black);

    CHECK(outlined && outlined->h > blended->h);
    TTF_SetFontOutline(font, 0);

    SDL_Surface *wrapped = TTF_RenderUTF8_Blended_Wrapped(font, "one two three four", black, 100);

    CHECK(wrapped && wrapped->w <= 100 && wrapped->h > 2 * blended->h);

    SDL_FreeSurface(solid);
    SDL_FreeSurface(shaded);
    SDL_FreeSurface(blended);
    SDL_FreeSurface(bold);
    SDL_FreeSurface(underlined);
    SDL_FreeSurface(outlined);
    SDL_FreeSurface(wrapped);
    return 0;
}

// Text on the screen, in a window.
static int shown(TTF_Font *font)
{
    SDL_Window  *window = SDL_CreateWindow("sdl2ttftest", 0, 0, 320, 200, 0);
    SDL_Surface *text   = TTF_RenderUTF8_Shaded(font, "DOS64", black, white);

    CHECK(window && text);

    SDL_Surface *screen = SDL_GetWindowSurface(window);

    CHECK(screen && SDL_FillRect(screen, NULL, SDL_MapRGB(screen->format, 255, 255, 255)) == 0);
    CHECK(SDL_BlitSurface(text, NULL, screen, NULL) == 0 && SDL_UpdateWindowSurface(window) == 0);
    CHECK(ink(screen) > 100);
    SDL_FreeSurface(text);
    SDL_DestroyWindow(window);
    return 0;
}

int main(int argc, char **argv)
{
    if(argc != 2)
    {
        puts("sdl2ttftest <font>");
        return 1;
    }

    CHECK(SDL_Init(SDL_INIT_VIDEO) == 0);
    CHECK(TTF_Init() == 0);

    TTF_Font *font = TTF_OpenFont(argv[1], 32);

    CHECK(font);

    if(fonts(font)) return 1;
    puts("sdl2ttftest: font");

    if(shaping(font)) return 1;
    puts("sdl2ttftest: shaping");

    if(rendering(font) || shown(font)) return 1;

    TTF_CloseFont(font);
    TTF_Quit();
    SDL_Quit();
    puts("sdl2ttftest: ok");
    return 0;
}