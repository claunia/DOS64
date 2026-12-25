// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file timer.c
 * @brief A program that uses TIMER$, the character device of TIMER.SYS, beside it: it reads the timer, sets it, and
 * times a wait with it, beside DOS64's own microsecond clock.
 *
 * TIMER [microseconds] sets the timer to the value given and leaves it running; without one, it shows the timer and
 * times a quarter of a second. TIMER.SYS must be loaded, by DEVICE= in CONFIG.SYS or DEVLOAD.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

/**
 * The timer's value: a device is opened by its name, as a file is, from any directory, and read to its end, as a file
 * is, which leaves it ready for the next reader. -1 when it cannot be read.
 */
static int64_t read_timer(void)
{
    int64_t device = dos64_open("TIMER$", DOS64_OPEN_READ, 0);

    if(device < 0) return -1;

    char    text[32];
    size_t  length = 0;
    int64_t got;

    while((got = dos64_read(device, text + length, sizeof(text) - 1 - length)) > 0 && length < sizeof(text) - 1)
        length += (size_t)got;

    dos64_close(device);

    if(!length) return -1;

    text[length] = 0;

    return strtoll(text, NULL, 10);
}

/** Sets the timer by writing the number of microseconds to it. */
static int set_timer(long long value)
{
    int64_t device = dos64_open("TIMER$", DOS64_OPEN_WRITE, 0);

    if(device < 0) return -1;

    char text[32];
    int  length = snprintf(text, sizeof(text), "%lld\r\n", value);
    int  r      = dos64_write(device, text, (size_t)length) == length ? 0 : -1;

    dos64_close(device);

    return r;
}

int main(int argc, char **argv)
{
    int64_t now = read_timer();

    if(now < 0)
    {
        printf("TIMER$ cannot be read: load TIMER.SYS first, with DEVLOAD TIMER.SYS.\n");
        return 1;
    }

    printf("TIMER$ reads %lld microseconds\n", (long long)now);

    if(argc > 1)
    {
        if(set_timer(atoll(argv[1])) < 0) return 1;

        printf("TIMER$ set to %lld, now reads %lld\n", atoll(argv[1]), (long long)read_timer());
        return 0;
    }

    // A quarter of a second, timed by the device and by DOS64's clock: the two agree to a few microseconds.
    set_timer(0);

    int64_t started = dos64_microseconds();

    dos64_sleep(250);

    int64_t timed = read_timer(), clock = dos64_microseconds() - started;

    printf("A wait of 250 ms took %lld microseconds by TIMER$, %lld by dos64_microseconds\n", (long long)timed,
           (long long)clock);

    return 0;
}