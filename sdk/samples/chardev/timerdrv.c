// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file timerdrv.c
 * @brief TIMER.SYS, a driver of a character device, TIMER$: a high-resolution timer that counts microseconds from
 * the processor's time stamp counter, read as a line of text and set by writing a number to it.
 *
 * DEVICE=TIMER.SYS [/Q] in CONFIG.SYS, or DEVLOAD TIMER.SYS, loads it. TYPE TIMER$ shows the microseconds counted
 * since it loaded or was last set; ECHO 0 > TIMER$ sets it back to 0. TIMER.EXE uses it from a program.
 *
 * The time stamp counter goes up at a steady rate, a few billion times a second: the driver measures that rate
 * against the kernel's milliseconds as it loads, and turns counts into microseconds with it. A driver of DOS64 has
 * a read, a write and a readiness function for its character device, but no IOCTL function, which DOS drivers had
 * for their control data: the timer is read and set as text instead.
 */

#include <dos64/driver.h>

static uint64_t rate;      ///< Counts of the time stamp counter a second.
static uint64_t zero;      ///< The count at which the timer was 0.
static char     line[24];  ///< What a read gives, made when a reader starts.
static size_t   length, position;

/**
 * The timer's microseconds now: whole seconds of counts, then the rest, as counts times a million would overflow 64
 * bits after an hour or so. A driver has no C library, nor the compiler's own for 128-bit division.
 */
static uint64_t microseconds(void)
{
    uint64_t counts = __builtin_ia32_rdtsc() - zero;

    return counts / rate * 1000000 + counts % rate * 1000000 / rate;
}

/**
 * Reads give the microseconds as a line of text, then the end, as a file would: TYPE stops there. The kernel does not
 * tell a character device when it is opened or closed, so a read that comes more than a tenth of a second after the
 * line's end is a new reader's, which gets a new line, rather than the end.
 */
static int64_t timer_read(void *context, void *buffer, size_t size)
{
    (void)context;

    static uint64_t ended;  ///< dos64k_ticks() when the line's end was read.

    if(position == length && length)
    {
        if(dos64k_ticks() - ended <= 100)
        {
            length = position = 0;
            return 0;
        }

        length = position = 0;
    }

    // A new reader gets the time of its first read.
    if(position == 0)
        length = (size_t)dos64k_format(line, sizeof(line), "%llu\r\n", (unsigned long long)microseconds());

    if(size > length - position) size = length - position;

    for(size_t i = 0; i < size; i++) ((char *)buffer)[i] = line[position + i];

    position += size;

    if(position == length) ended = dos64k_ticks();

    return (int64_t)size;
}

/** A number written sets the timer to so many microseconds; what follows its digits, as an end of line, is ignored. */
static int64_t timer_write(void *context, const void *buffer, size_t size)
{
    (void)context;

    const char *text  = buffer;
    uint64_t    value = 0;
    size_t      i     = 0;

    while(i < size && text[i] == ' ') i++;

    if(i == size || text[i] < '0' || text[i] > '9') return -DOS64_E_INVALID_DATA;

    for(; i < size && text[i] >= '0' && text[i] <= '9'; i++) value = value * 10 + (uint64_t)(text[i] - '0');

    // The timer is value now: its zero was value microseconds ago.
    zero   = __builtin_ia32_rdtsc() - (value / 1000000 * rate + value % 1000000 * rate / 1000000);
    length = position = 0;

    return (int64_t)size;
}

static const dos64_char_device device = {"TIMER$", NULL, timer_read, timer_write, NULL};

/**
 * Reads the command line, which may have /Q alone: true with @p quiet set when it is right. A driver refuses what it
 * does not take, saying what it is, rather than ignoring it, and does not load.
 */
static bool command_line(const char *arguments, bool *quiet)
{
    *quiet = false;

    for(const char *s = arguments ? arguments : ""; *s;)
    {
        if(*s == ' ' || *s == '\t')
        {
            s++;
            continue;
        }

        const char *word = s;

        while(*s && *s != ' ' && *s != '\t') s++;

        if((word[0] == '/' || word[0] == '-') && (word[1] | 0x20) == 'q' && s == word + 2)
            *quiet = true;
        else
            return false;  // DOS64 says "Unknown or incorrect parameter in command line" itself.
    }

    return true;
}

int DriverEntry(const dos64_driver_info *info)
{
    bool quiet;

    if(!command_line(info->arguments, &quiet)) return -DOS64_E_INVALID_PARAMETER;

    // The counter's rate: its counts over a tenth of a second of the kernel's clock, started and ended on a tick's
    // edge, as a millisecond more or less at either end would make it a hundredth wrong.
    uint64_t start = dos64k_ticks();

    while(dos64k_ticks() == start) {}

    uint64_t ticks = dos64k_ticks(), counts = __builtin_ia32_rdtsc();

    dos64k_sleep(100);

    for(start = dos64k_ticks(); dos64k_ticks() == start;) {}

    uint64_t end = __builtin_ia32_rdtsc();

    ticks = dos64k_ticks() - ticks;
    rate  = (end - counts) * 1000 / (ticks ? ticks : 1);

    if(!rate) return -DOS64_E_NOT_SUPPORTED;

    zero = __builtin_ia32_rdtsc();

    int r = dos64k_add_char_device(&device);

    // Drivers say what they are as they load, unless their command line has /Q.
    if(r == 0 && !quiet)
        dos64k_print("TIMER.SYS: the TIMER$ device, microseconds from a counter of %llu MHz",
                     (unsigned long long)(rate / 1000000));

    return r;
}