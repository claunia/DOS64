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
 * @file sdl3ttftest.c
 * @brief Draws text with the SDK's SDL_ttf for SDL 3 on DOS64.
 *
 * SDL3TTF <font> takes Arimo Regular, which has Latin and Hebrew letters and kerns its pairs.
 */
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>

#define CHECK(condition)                                                           \
    do                                                                             \
    {                                                                              \
        if(!(condition))                                                           \
        {                                                                          \
            printf("sdl3ttftest: line %d: %s\n", __LINE__, SDL_GetError());        \
            return 1;                                                              \
        }                                                                          \
    } while(0)

static const SDL_Color black = {0, 0, 0, 255};
static const SDL_Color white = {255, 255, 255, 255};

static int width(TTF_Font *font, const char *text)
{
    int w = 0;

    return TTF_GetStringSize(font, text, 0, &w, NULL) ? w : -1;
}

// The pixels of a picture that are darker than grey, once it lies on white.
static int ink(SDL_Surface *text)
{
    SDL_Surface *page  = SDL_CreateSurface(text->w, text->h, SDL_PIXELFORMAT_ARGB8888);
    int          count = 0;

    if(!page || !SDL_FillSurfaceRect(page, NULL, 0xFFFFFFFF) || !SDL_BlitSurface(text, NULL, page, NULL)) return -1;

    for(int y = 0; y < page->h; y++)
        for(int x = 0; x < page->w; x++)
            if((((const Uint32 *)((const Uint8 *)page->pixels + (size_t)y * page->pitch))[x] & 0xFF) < 128) count++;

    SDL_DestroySurface(page);
    return count;
}

static int same(const SDL_Surface *one, const SDL_Surface *other)
{
    if(one->w != other->w || one->h != other->h) return 0;

    for(int y = 0; y < one->h; y++)
        if(memcmp((const Uint8 *)one->pixels + (size_t)y * one->pitch,
                  (const Uint8 *)other->pixels + (size_t)y * other->pitch,
                  (size_t)one->w * SDL_BYTESPERPIXEL(one->format)))
            return 0;

    return 1;
}

static SDL_Surface *blended(TTF_Font *font, const char *text)
{
    return TTF_RenderText_Blended(font, text, 0, black);
}

static int fonts(TTF_Font *font)
{
    int major = 0, minor = 0, patch = 0;

    TTF_GetFreeTypeVersion(&major, &minor, &patch);
    CHECK(major == 2 && minor == 15);
    TTF_GetHarfBuzzVersion(&major, &minor, &patch);
    CHECK(major == 15 && minor == 2);
    CHECK(strcmp(TTF_GetFontFamilyName(font), "Arimo") == 0);
    CHECK(TTF_GetFontHeight(font) >= 32 && TTF_GetFontAscent(font) > 0 && TTF_GetFontDescent(font) < 0);
    CHECK(TTF_FontHasGlyph(font, 0x5D0) && !TTF_FontHasGlyph(font, 0x4E00));
    return 0;
}

static int shaping(TTF_Font *font)
{
    // Kerning brings A and V together.
    const int kerned = width(font, "AVAVAV");

    TTF_SetFontKerning(font, false);
    CHECK(kerned > 0 && kerned < width(font, "AVAVAV"));
    TTF_SetFontKerning(font, true);

    // HarfBuzz composes a letter and a combining accent into the accented letter.
    SDL_Surface *composed = blended(font, "caf\xC3\xA9");
    SDL_Surface *combined = blended(font, "cafe\xCC\x81");

    CHECK(composed && combined && same(composed, combined));
    SDL_DestroySurface(composed);
    SDL_DestroySurface(combined);

    // Hebrew is drawn from right to left unasked: two letters are then the other two, swapped, drawn from left to right.
    SDL_Surface *natural = blended(font, "\xD7\x90\xD7\x91");

    CHECK(TTF_SetFontScript(font, TTF_StringToTag("Hebr")) && TTF_SetFontDirection(font, TTF_DIRECTION_LTR));

    SDL_Surface *swapped = blended(font, "\xD7\x91\xD7\x90");
    SDL_Surface *forward = blended(font, "\xD7\x90\xD7\x91");

    CHECK(natural && swapped && forward && same(swapped, natural) && !same(forward, natural));
    CHECK(TTF_SetFontScript(font, TTF_StringToTag("Latn")) && TTF_SetFontDirection(font, TTF_DIRECTION_LTR));
    SDL_DestroySurface(natural);
    SDL_DestroySurface(swapped);
    SDL_DestroySurface(forward);
    return 0;
}

static int rendering(TTF_Font *font)
{
    SDL_Surface *solid  = TTF_RenderText_Solid(font, "DOS64", 0, black);
    SDL_Surface *shaded = TTF_RenderText_Shaded(font, "DOS64", 0, black, white);
    SDL_Surface *smooth = blended(font, "DOS64");

    CHECK(solid && shaded && smooth);

    const int plain = ink(smooth);

    CHECK(ink(solid) > 100 && ink(shaded) > 100 && plain > 100);

    TTF_SetFontStyle(font, TTF_STYLE_BOLD);

    SDL_Surface *bold = blended(font, "DOS64");

    CHECK(bold && ink(bold) > plain);
    TTF_SetFontStyle(font, TTF_STYLE_UNDERLINE);

    SDL_Surface *underlined = blended(font, "DOS64");

    CHECK(underlined && ink(underlined) > plain);
    TTF_SetFontStyle(font, TTF_STYLE_NORMAL);
    CHECK(TTF_SetFontOutline(font, 2));

    SDL_Surface *outlined = blended(font, "DOS64");

    CHECK(outlined && outlined->h > smooth->h);
    CHECK(TTF_SetFontOutline(font, 0));

    SDL_Surface *wrapped = TTF_RenderText_Blended_Wrapped(font, "one two three four", 0, black, 100);

    CHECK(wrapped && wrapped->w <= 100 && wrapped->h > 2 * smooth->h);

    SDL_DestroySurface(solid);
    SDL_DestroySurface(shaded);
    SDL_DestroySurface(smooth);
    SDL_DestroySurface(bold);
    SDL_DestroySurface(underlined);
    SDL_DestroySurface(outlined);
    SDL_DestroySurface(wrapped);
    return 0;
}

// Text objects, drawn on a window's surface and then by a renderer.
static int engines(TTF_Font *font)
{
    SDL_Window *window = SDL_CreateWindow("sdl3ttftest", 320, 200, 0);

    CHECK(window);

    SDL_Surface     *screen = SDL_GetWindowSurface(window);
    TTF_TextEngine  *engine = TTF_CreateSurfaceTextEngine();

    CHECK(screen && engine);

    TTF_Text *text = TTF_CreateText(engine, font, "DOS", 0);
    int       w = 0, longer = 0;

    CHECK(text && TTF_SetTextColor(text, 0, 0, 0, 255) && TTF_GetTextSize(text, &w, NULL) && w > 0);
    CHECK(TTF_AppendTextString(text, "64", 0) && TTF_GetTextSize(text, &longer, NULL) && longer > w);
    CHECK(SDL_FillSurfaceRect(screen, NULL, SDL_MapSurfaceRGB(screen, 255, 255, 255)));
    CHECK(TTF_DrawSurfaceText(text, 0, 0, screen) && SDL_UpdateWindowSurface(window));
    CHECK(ink(screen) > 100);
    TTF_DestroyText(text);
    TTF_DestroySurfaceTextEngine(engine);
    CHECK(SDL_DestroyWindowSurface(window));

    SDL_Renderer *renderer = SDL_CreateRenderer(window, NULL);

    CHECK(renderer);
    engine = TTF_CreateRendererTextEngine(renderer);
    CHECK(engine);
    text = TTF_CreateText(engine, font, "DOS64", 0);
    CHECK(text && TTF_SetTextColor(text, 0, 0, 0, 255));
    CHECK(SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255) && SDL_RenderClear(renderer));
    CHECK(TTF_DrawRendererText(text, 0, 0));

    SDL_Surface *drawn = SDL_RenderReadPixels(renderer, NULL);

    CHECK(drawn && ink(drawn) > 100);
    CHECK(SDL_RenderPresent(renderer));
    SDL_DestroySurface(drawn);
    TTF_DestroyText(text);
    TTF_DestroyRendererTextEngine(engine);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    return 0;
}

int main(int argc, char **argv)
{
    if(argc != 2)
    {
        puts("sdl3ttftest <font>");
        return 1;
    }

    CHECK(SDL_Init(SDL_INIT_VIDEO));
    CHECK(TTF_Init());

    TTF_Font *font = TTF_OpenFont(argv[1], 32);

    CHECK(font);

    if(fonts(font)) return 1;
    puts("sdl3ttftest: font");

    if(shaping(font)) return 1;
    puts("sdl3ttftest: shaping");

    if(rendering(font) || engines(font)) return 1;

    TTF_CloseFont(font);
    TTF_Quit();
    SDL_Quit();
    puts("sdl3ttftest: ok");
    return 0;
}