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
 * @file gifcheck.c
 * @brief Checks the SDK's giflib: an animation written by name and through a DOS64 handle reads back as it was, and
 * what is not a GIF, not there or already there is refused. Prints "gifcheck: ok".
 */

#include <dos64.h>
#include <gif_lib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH  37
#define HEIGHT 23
#define FRAMES 3

#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            printf("gifcheck: line %d: %s\n", __LINE__, #condition);                                                   \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

static GifByteType pixel(int frame, int x, int y) { return (GifByteType)((x * 7 + y * 3 + frame * 11) & 255); }

static void write_animation(GifFileType *gif)
{
    GifColorType colors[256];

    for (int i = 0; i < 256; i++)
        colors[i] = (GifColorType){(GifByteType)i, (GifByteType)(255 - i), (GifByteType)(i / 2)};

    gif->SWidth           = WIDTH;
    gif->SHeight          = HEIGHT;
    gif->SColorResolution = 8;
    gif->SColorMap        = GifMakeMapObject(256, colors);
    CHECK(gif->SColorMap != NULL);

    for (int frame = 0; frame < FRAMES; frame++)
    {
        SavedImage *image = GifMakeSavedImage(gif, NULL);
        CHECK(image != NULL);
        image->ImageDesc  = (GifImageDesc){0, 0, WIDTH, HEIGHT, frame == 1, NULL};
        image->RasterBits = malloc(WIDTH * HEIGHT);
        CHECK(image->RasterBits != NULL);

        for (int y = 0; y < HEIGHT; y++)
            for (int x = 0; x < WIDTH; x++) image->RasterBits[y * WIDTH + x] = pixel(frame, x, y);

        GraphicsControlBlock control = {DISPOSE_DO_NOT, false, 10 + frame, NO_TRANSPARENT_COLOR};
        CHECK(EGifGCBToSavedExtension(&control, gif, frame) == GIF_OK);
    }

    int error = 0;
    CHECK(EGifSpew(gif, &error) == GIF_OK);
}

static void read_animation(const char *name, GifFileType *gif)
{
    int error = 0;

    CHECK(gif != NULL);
    CHECK(DGifSlurp(gif) == GIF_OK);
    CHECK(gif->SWidth == WIDTH && gif->SHeight == HEIGHT && gif->ImageCount == FRAMES);
    CHECK(gif->SColorMap != NULL && gif->SColorMap->ColorCount == 256 && gif->SColorMap->Colors[5].Green == 250);

    for (int frame = 0; frame < FRAMES; frame++)
    {
        GraphicsControlBlock control;
        CHECK(DGifSavedExtensionToGCB(gif, frame, &control) == GIF_OK);
        CHECK(control.DelayTime == 10 + frame);

        for (int y = 0; y < HEIGHT; y++)
            for (int x = 0; x < WIDTH; x++)
                CHECK(gif->SavedImages[frame].RasterBits[y * WIDTH + x] == pixel(frame, x, y));
    }

    CHECK(DGifCloseFile(gif, &error) == GIF_OK);
    printf("gifcheck: %s read back\n", name);
}

int main(void)
{
    int error = 0;

    // By name.
    GifFileType *gif = EGifOpenFileName("GIFCHECK.GIF", false, &error);
    CHECK(gif != NULL);
    write_animation(gif);
    read_animation("by name", DGifOpenFileName("GIFCHECK.GIF", &error));

    CHECK(EGifOpenFileName("GIFCHECK.GIF", true, &error) == NULL && error == E_GIF_ERR_OPEN_FAILED);

    // Through DOS64 handles, which giflib closes.
    int handle = (int)dos64_create("GIFCHECK.GIF", 0);
    CHECK(handle >= 0);
    gif = EGifOpenFileHandle(handle, &error);
    CHECK(gif != NULL);
    write_animation(gif);
    handle = (int)dos64_open("GIFCHECK.GIF", DOS64_OPEN_READ, 0);
    CHECK(handle >= 0);
    read_animation("by handle", DGifOpenFileHandle(handle, &error));
    CHECK(dos64_close(handle) < 0);

    CHECK(DGifOpenFileName("NOSUCH.GIF", &error) == NULL && error == D_GIF_ERR_OPEN_FAILED);

    FILE *file = fopen("GIFCHECK.GIF", "wb");
    CHECK(file != NULL && fputs("Not a GIF image at all.", file) >= 0 && fclose(file) == 0);
    CHECK(DGifOpenFileName("GIFCHECK.GIF", &error) == NULL && error == D_GIF_ERR_NOT_GIF_FILE);
    CHECK(GifErrorString(error) != NULL);
    CHECK(remove("GIFCHECK.GIF") == 0);

    puts("gifcheck: ok");
    return 0;
}