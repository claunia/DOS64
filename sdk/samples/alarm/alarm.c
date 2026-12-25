// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file alarm.c
 * @brief An alarm clock: the program sleeps until the time given, counting down, then sounds an alarm on the PC
 * speaker and the sound card and shows its message in a box in the middle of the screen until a key is pressed.
 *
 * ALARM hh:mm[:ss] [message] rings at that time today, or tomorrow when it has gone; ALARM +seconds [message] rings
 * that many seconds from now. A key pressed while it waits calls the alarm off.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define BOX  0x4F  ///< Bright white on red.
#define TONE 400   ///< The alarm's pitch, in hertz.

/** Seconds since midnight of a local time. */
static long seconds_of(const dos64_time *t) { return t->hour * 3600L + t->minute * 60L + t->second; }

/** Draws @p message in a box in the middle of the screen, in the cells of the text mode. */
static void show_box(const char *message, const char *when)
{
    size_t   width = strlen(message) > strlen(when) ? strlen(message) : strlen(when);
    unsigned left, top = 9;

    if(width > 70) width = 70;

    left = (unsigned)(80 - width - 4) / 2;

    // A window of 7 rows, cleared in the box's colours, with the time and the message inside.
    dos64_rect box = {(uint16_t)top, (uint16_t)left, (uint16_t)(top + 6), (uint16_t)(left + width + 3)};

    dos64_video_scroll(&box, 0, BOX);
    dos64_video_write_string(top + 2, left + 2, when, strlen(when) < width ? strlen(when) : width, BOX, 0);
    dos64_video_write_string(top + 4, left + 2, message, strlen(message) < width ? strlen(message) : width, BOX, 0);
}

int main(int argc, char **argv)
{
    if(argc < 2)
    {
        printf("ALARM hh:mm[:ss] [message], or ALARM +seconds [message]\n");
        return 1;
    }

    dos64_time now;
    long       wait;
    unsigned   hour = 0, minute = 0, second = 0;

    dos64_get_time(&now);

    // When to ring: in so many seconds, or at a time of the day, tomorrow if it has gone today.
    if(argv[1][0] == '+')
        wait = atol(argv[1] + 1);
    else if(sscanf(argv[1], "%u:%u:%u", &hour, &minute, &second) >= 2 && hour < 24 && minute < 60 && second < 60)
    {
        wait = hour * 3600L + minute * 60L + second - seconds_of(&now);

        if(wait < 0) wait += 24 * 3600L;
    }
    else
    {
        printf("Not a time: %s\n", argv[1]);
        return 1;
    }

    // The message: the rest of the arguments, joined by spaces.
    char message[256] = "";

    for(int i = 2; i < argc; i++)
    {
        if(i > 2) strncat(message, " ", sizeof(message) - strlen(message) - 1);

        strncat(message, argv[i], sizeof(message) - strlen(message) - 1);
    }

    if(!message[0]) strcpy(message, "Time is up!");

    // Waiting on the microsecond clock, which does not jump when the time of day is set, a second's sleep at a time:
    // while a program sleeps, the processor rests.
    int64_t ring = dos64_microseconds() + (int64_t)wait * 1000000;
    long    left = -1;

    while(dos64_microseconds() < ring)
    {
        long now_left = (long)((ring - dos64_microseconds() + 999999) / 1000000);

        if(now_left != left)
        {
            left = now_left;
            printf("\rRinging in %02ld:%02ld:%02ld ", left / 3600, left / 60 % 60, left % 60);
            fflush(stdout);
        }

        if(dos64_console_status())
        {
            dos64_console_read(0);
            printf("\nAlarm called off\n");
            return 1;
        }

        int64_t rest = (ring - dos64_microseconds()) / 1000;

        dos64_sleep(rest > 250 ? 250 : rest > 0 ? (uint64_t)rest : 0);
    }

    dos64_get_time(&now);

    char when[32];

    snprintf(when, sizeof(when), "Alarm at %02u:%02u:%02u", now.hour, now.minute, now.second);
    printf("\n%s: %s\n", when, message);
    fflush(stdout);

    // The box, then three beeps a second, which dos64_beep() plays without waiting, until a key.
    show_box(message, when);

    for(int rings = 0; !dos64_console_status() && rings < 60; rings++)
    {
        for(int beep = 0; beep < 3; beep++)
        {
            dos64_beep(TONE, 120);
            dos64_sleep(200);
        }

        dos64_sleep(400);
    }

    if(dos64_console_status()) dos64_console_read(0);

    dos64_beep(0, 0);

    return 0;
}