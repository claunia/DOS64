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
 * @brief A program that uses TIMER$, the character device of TIMER.SYS, through its IOCTLs: it reads the timer and how
 * fine it is, sets, stops, starts and resets it, and times a wait with it, beside DOS64's own microsecond clock.
 *
 * TIMER [microseconds | /STOP | /START | /RESET] sets the timer to the value given, stops it, starts it again or sets
 * it back to 0; without one, it shows the timer and its counter, times a quarter of a second, and shows that a stopped
 * timer stands still. TIMER.SYS must be loaded, by DEVICE= in CONFIG.SYS or DEVLOAD.
 */

#include <stdio.h>
#include <stdlib.h>

#include <dos64.h>

#include "timer.h"

/** The timer's status, read from its control channel, as INT 21h AX=4402h read a DOS device's: 0, or -1. */
static int get_status(int64_t device, timer_status *status)
{
    dos64_control_request request = {status, sizeof(*status), 0};

    return dos64_ioctl(device, DOS64_IOCTL_READ_CONTROL, (uint64_t)&request) == sizeof(*status) ? 0 : -1;
}

/** Sends the timer a command on its control channel, as INT 21h AX=4403h did: 0, or -1. */
static int command(int64_t device, uint32_t what, uint64_t value)
{
    timer_command         c       = {what, 0, value};
    dos64_control_request request = {&c, sizeof(c), 0};

    return dos64_ioctl(device, DOS64_IOCTL_WRITE_CONTROL, (uint64_t)&request) == sizeof(c) ? 0 : -1;
}

/** The timer's microseconds now, or -1. */
static int64_t now(int64_t device)
{
    timer_status status;

    return get_status(device, &status) ? -1 : (int64_t)status.microseconds;
}

/** A switch of the command line, given without regard to case. */
static int is(const char *argument, const char *name)
{
    for(; *argument && *name; argument++, name++)
        if((*argument | 0x20) != (*name | 0x20)) return 0;

    return !*argument && !*name;
}

int main(int argc, char **argv)
{
    // A device is opened by its name, as a file is, from any directory: TIMER.SYS is told, and counts its readers.
    int64_t device = dos64_open("TIMER$", DOS64_OPEN_READ_WRITE, 0);

    if(device < 0)
    {
        printf("TIMER$ cannot be opened: load TIMER.SYS first, with DEVLOAD TIMER.SYS.\n");
        return 1;
    }

    // A device with a control channel says so in its information.
    timer_status status;

    if(!(dos64_ioctl(device, DOS64_IOCTL_GET_INFO, 0) & DOS64_DEVICE_IOCTL) || get_status(device, &status))
    {
        printf("TIMER$ has no IOCTLs: it is not TIMER.SYS's device.\n");
        dos64_close(device);
        return 1;
    }

    printf("TIMER$ reads %llu microseconds, %s; its counter runs at %llu MHz, a count every %lu ns; %lu reader%s\n",
           (unsigned long long)status.microseconds, status.running ? "running" : "stopped",
           (unsigned long long)(status.frequency / 1000000), (unsigned long)status.resolution,
           (unsigned long)status.readers, status.readers == 1 ? "" : "s");

    int result = 0;

    if(argc > 1)
    {
        // A command, and what the line after it says it did.
        uint32_t    what  = TIMER_SET;
        uint64_t    value = 0;
        const char *done  = "now reads";

        if(is(argv[1], "/STOP"))
        {
            what = TIMER_STOP;
            done = "stopped at";
        }
        else if(is(argv[1], "/START"))
        {
            what = TIMER_START;
            done = "started at";
        }
        else if(is(argv[1], "/RESET"))
        {
            what = TIMER_RESET;
            done = "reset, now reads";
        }
        else if(argv[1][0] >= '0' && argv[1][0] <= '9')
            value = strtoull(argv[1], NULL, 10);
        else
        {
            printf("Use TIMER [microseconds | /STOP | /START | /RESET].\n");
            dos64_close(device);
            return 1;
        }

        result = command(device, what, value);

        if(!result && what == TIMER_SET) printf("TIMER$ set to %llu, ", (unsigned long long)value);
        if(!result) printf("%s%s %lld\n", what == TIMER_SET ? "" : "TIMER$ ", done, (long long)now(device));
    }
    else
    {
        // A quarter of a second, timed by the device and by DOS64's clock: the two agree to a few microseconds.
        command(device, TIMER_RESET, 0);

        int64_t started = dos64_microseconds();

        dos64_sleep(250);

        int64_t timed = now(device), clock = dos64_microseconds() - started;

        printf("A wait of 250 ms took %lld microseconds by TIMER$, %lld by dos64_microseconds\n", (long long)timed,
               (long long)clock);

        // Stopped, it stands still through a tenth of a second; started, it goes on from there.
        command(device, TIMER_STOP, 0);

        int64_t before = now(device);

        dos64_sleep(100);

        int64_t after = now(device);

        command(device, TIMER_START, 0);
        printf("Stopped for 100 ms, TIMER$ went from %lld to %lld microseconds\n", (long long)before, (long long)after);
    }

    dos64_close(device);
    return result ? 1 : 0;
}