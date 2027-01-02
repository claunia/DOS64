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
 * @file xmptest.c
 * @brief Checks the SDK's libxmp: a module made here is loaded from its file and played, and the modules whose names
 * are given are loaded and played too.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xmp.h>

#define CHECK(condition)                                            \
    do                                                              \
    {                                                               \
        if(!(condition))                                            \
        {                                                           \
            printf("xmptest: line %d: %s\n", __LINE__, #condition); \
            exit(1);                                                \
        }                                                           \
    } while(0)

#define SAMPLE_BYTES 64

/* A four-channel ProTracker module: one pattern, whose first row plays a square wave. */
static void make_module(const char *name)
{
    static unsigned char module[1084 + 1024 + SAMPLE_BYTES];
    unsigned char       *sample = module + 20;
    FILE                *file   = fopen(name, "wb");

    memcpy(module, "DOS64", 5);
    sample[23] = SAMPLE_BYTES / 2; /* the length, in words */
    sample[25] = 64;               /* the volume */
    sample[29] = SAMPLE_BYTES / 2; /* looped from the start, whole */
    module[950] = 1;               /* one position */
    module[951] = 127;
    memcpy(module + 1080, "M.K.", 4);
    module[1084] = 0x01; /* period 428, C-2 */
    module[1085] = 0xAC;
    module[1086] = 0x10; /* sample 1 */

    for(int i = 0; i < SAMPLE_BYTES; i++)
        module[1084 + 1024 + i] = i < SAMPLE_BYTES / 2 ? 0x40 : 0xC0;

    CHECK(file != NULL && fwrite(module, 1, sizeof(module), file) == sizeof(module) && fclose(file) == 0);
}

/* Loads a module, plays a second of it, and returns the loudest sample. */
static int play(const char *name, int show)
{
    xmp_context            context = xmp_create_context();
    struct xmp_module_info module;
    struct xmp_frame_info  frame;
    int                    peak = 0;
    long                   bytes = 0;

    CHECK(context != NULL);
    CHECK(xmp_load_module(context, name) == 0);
    xmp_get_module_info(context, &module);
    CHECK(xmp_start_player(context, 44100, 0) == 0);

    while(bytes < 44100L * 4)
    {
        CHECK(xmp_play_frame(context) == 0);
        xmp_get_frame_info(context, &frame);

        const short *samples = frame.buffer;

        for(int i = 0; i < frame.buffer_size / 2; i++)
            peak = abs(samples[i]) > peak ? abs(samples[i]) : peak;

        bytes += frame.buffer_size;
    }

    if(show)
        printf("xmptest: %s: %d channels, %s\n", name, module.mod->chn, module.mod->type);

    xmp_end_player(context);
    xmp_release_module(context);
    xmp_free_context(context);
    return peak;
}

int main(int argc, char **argv)
{
    CHECK(strcmp(xmp_version, "4.7.4") == 0);
    make_module("XMP.MOD");

    struct xmp_test_info info;

    CHECK(xmp_test_module("XMP.MOD", &info) == 0 && strcmp(info.name, "DOS64") == 0);
    CHECK(play("XMP.MOD", 0) > 1000);
    CHECK(remove("XMP.MOD") == 0);

    for(int i = 1; i < argc; i++)
    {
        play(argv[i], 1);
    }

    puts("xmptest: ok");
    return 0;
}