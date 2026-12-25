// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file devices.c
 * @brief The audio devices, as MIXER shows them: each with its rate, the formats its streams take, whether it records,
 * and its volume controls read; the default devices chosen, and a volume set.
 *
 * DEVICES lists them. DEVICES /O:n makes device n the one that plays, DEVICES /I:n the one that records, and DEVICES
 * /V:device,control,left[,right] sets a volume, the device S for the system's, the control MASTER, PCM, LINE, MIC or
 * CD, the levels from 0 to 100.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

/** The volume controls' names, by DOS64_AUDIO_VOLUME_*. */
static const char *const controls[] = {"MASTER", "PCM", "LINE", "MIC", "CD"};

/** Shows a volume, left | right << 8 as dos64_audio_get_volume() gives it. */
static void show_volume(const char *name, int64_t volume)
{
    if(volume < 0)
        printf("    %-7s cannot be read\n", name);
    else
        printf("    %-7s left %3u%%, right %3u%%\n", name, (unsigned)(volume & 0xFF), (unsigned)(volume >> 8 & 0xFF));
}

/** Tries a stream of each of a few formats on @p device, closing each at once, and lists those it takes. */
static void show_formats(unsigned device, int input)
{
    static const dos64_audio_format formats[] = {
        { 8000, 1,  8, 0, 0},
        {11025, 1,  8, 0, 0},
        {22050, 2,  8, 0, 0},
        {44100, 2, 16, 0, 0},
        {48000, 2, 16, 0, 0},
        {96000, 2, 16, 0, 0},
    };

    printf("  Streams that %s:", input ? "record" : "play");

    for(size_t i = 0; i < sizeof(formats) / sizeof(formats[0]); i++)
    {
        dos64_audio_format format = formats[i];

        format.flags = input ? DOS64_AUDIO_INPUT : 0;

        int64_t stream = dos64_audio_open((int)device, &format);

        if(stream < 0) continue;

        printf(" %u Hz %s %u-bit;", format.rate, format.channels == 2 ? "stereo" : "mono", format.bits);
        dos64_audio_close(stream, 0);
    }

    printf("\n");
}

static void list(void)
{
    int64_t output = dos64_audio_get_default(DOS64_AUDIO_DEFAULT_OUTPUT);
    int64_t input  = dos64_audio_get_default(DOS64_AUDIO_DEFAULT_INPUT);

    unsigned count = 0;

    for(unsigned i = 0;; i++, count++)
    {
        dos64_audio_device_info info;

        memset(&info, 0, sizeof(info));

        if(dos64_audio_info(i, &info) < 0) break;

        printf("Device %u: %s%s%s\n", i, info.name, (int64_t)i == output ? " (plays by default)" : "",
               (int64_t)i == input ? " (records by default)" : "");

        // The kernel converts every stream to the rate the device plays at, and mixes those that play.
        printf("  Plays at %u Hz%s; %u streams open on it\n", info.rate, info.input ? ", and records" : "",
               info.streams);
        show_formats(i, 0);

        if(info.input) show_formats(i, 1);

        printf("  Volumes:\n");

        for(unsigned c = 0; c < sizeof(controls) / sizeof(controls[0]); c++)
            if(info.volumes & 1u << c) show_volume(controls[c], dos64_audio_get_volume(i, c));
    }

    if(!count)
    {
        printf("There is no audio device.\n");
        return;
    }

    // Over every device's volumes, the system's, which the kernel's mixer applies to all that plays.
    printf("The system's volume:\n");
    show_volume(controls[DOS64_AUDIO_VOLUME_MASTER],
                dos64_audio_get_volume(DOS64_AUDIO_SYSTEM, DOS64_AUDIO_VOLUME_MASTER));
}

/** /V:device,control,left[,right]. */
static int set_volume(const char *value)
{
    char text[64], *parts[4] = {NULL};
    int  count = 0;

    snprintf(text, sizeof(text), "%s", value);

    for(char *part = strtok(text, ","); part && count < 4; part = strtok(NULL, ",")) parts[count++] = part;

    if(count < 3)
    {
        printf("Give /V:device,control,left[,right].\n");
        return 1;
    }

    unsigned device = dos64_stricmp(parts[0], "S") ? (unsigned)atoi(parts[0]) : DOS64_AUDIO_SYSTEM;
    unsigned control;

    for(control = 0; control < sizeof(controls) / sizeof(controls[0]); control++)
        if(!dos64_stricmp(parts[1], controls[control])) break;

    unsigned left = (unsigned)atoi(parts[2]), right = count > 3 ? (unsigned)atoi(parts[3]) : left;

    if(control == sizeof(controls) / sizeof(controls[0]) || left > 100 || right > 100)
    {
        printf("The control is MASTER, PCM, LINE, MIC or CD, and the levels from 0 to 100.\n");
        return 1;
    }

    int64_t result = dos64_audio_set_volume(device, control, left, right);

    if(result < 0)
    {
        printf("The volume was not set: error %lld.\n", (long long)-result);
        return 1;
    }

    show_volume(controls[control], dos64_audio_get_volume(device, control));
    return 0;
}

int main(int argc, char **argv)
{
    if(argc < 2)
    {
        list();
        return 0;
    }

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if((a[0] == '/' || a[0] == '-') && (a[1] == 'O' || a[1] == 'o' || a[1] == 'I' || a[1] == 'i') && a[2] == ':')
        {
            unsigned which  = a[1] == 'O' || a[1] == 'o' ? DOS64_AUDIO_DEFAULT_OUTPUT : DOS64_AUDIO_DEFAULT_INPUT;
            int64_t  result = dos64_audio_set_default(which, (unsigned)atoi(a + 3));

            if(result < 0)
            {
                printf("Device %s cannot be the default: error %lld.\n", a + 3, (long long)-result);
                return 1;
            }

            printf("Device %s now %s by default.\n", a + 3, which == DOS64_AUDIO_DEFAULT_OUTPUT ? "plays" : "records");
        }
        else if((a[0] == '/' || a[0] == '-') && (a[1] == 'V' || a[1] == 'v') && a[2] == ':')
        {
            if(set_volume(a + 3)) return 1;
        }
        else
        {
            printf("DEVICES [/O:n] [/I:n] [/V:device,control,left[,right]]\n");
            return 1;
        }
    }

    return 0;
}