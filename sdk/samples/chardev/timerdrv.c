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
 * the processor's time stamp counter, read and set by programs through its IOCTLs.
 *
 * DEVICE=TIMER.SYS [/Q] in CONFIG.SYS, or DEVLOAD TIMER.SYS, loads it. Its control channel, which a program reads with
 * DOS64_IOCTL_READ_CONTROL and writes with DOS64_IOCTL_WRITE_CONTROL (INT 21h AX=4402h and AX=4403h on DOS), takes the
 * binary structures of timer.h: the timer's value, its counter's frequency and resolution, whether it runs and how
 * many programs have it open; and commands that set, start, stop and reset it. TIMER.EXE uses them. The device also
 * reads as a line of text, so that TYPE TIMER$ shows the microseconds, and takes a number written to it, so that
 * ECHO 0 > TIMER$ sets it back to 0.
 *
 * The time stamp counter goes up at a steady rate, a few billion times a second: the driver measures that rate
 * against the kernel's milliseconds as it loads, and turns counts into microseconds with it. The kernel tells the
 * driver when a program opens TIMER$ and when it closes it, so that each reader gets a new line, and the status can
 * say how many readers it has.
 */

#include <dos64/driver.h>

#include "timer.h"

static uint64_t rate;      ///< Counts of the time stamp counter a second.
static uint64_t zero;      ///< The count at which the timer was 0, while it runs.
static uint64_t stopped;   ///< The microseconds it stopped at, while it does not run.
static bool     running;   ///< Whether it runs.
static uint32_t readers;   ///< Opens not closed yet.
static char     line[24];  ///< What a read gives, made at a reader's first read.
static size_t   length, position;

/**
 * Counts of the time stamp counter as microseconds: whole seconds, then the rest, as counts times a million would
 * overflow 64 bits after an hour or so. A driver has no C library, nor the compiler's own for 128-bit division.
 */
static uint64_t to_microseconds(uint64_t counts) { return counts / rate * 1000000 + counts % rate * 1000000 / rate; }

/** The timer's microseconds now. */
static uint64_t microseconds(void) { return running ? to_microseconds(__builtin_ia32_rdtsc() - zero) : stopped; }

/** Makes the timer @p value microseconds now, running or stopped as it is. */
static void set(uint64_t value)
{
    stopped = value;
    zero    = __builtin_ia32_rdtsc() - (value / 1000000 * rate + value % 1000000 * rate / 1000000);
}

/** A program opened TIMER$: it is a new reader, which gets a new line. Returning an error would refuse it. */
static int timer_open(void *context)
{
    (void)context;

    readers++;
    length = position = 0;
    return 0;
}

/** A program closed what it opened, as it ended or closed its last handle of it. */
static void timer_close(void *context)
{
    (void)context;
    readers--;
}

/** Reads give the microseconds as a line of text, then the end, as a file would: TYPE stops there. */
static int64_t timer_read(void *context, void *buffer, size_t size)
{
    (void)context;

    // A reader gets the time of its first read.
    if(!length) length = (size_t)dos64k_format(line, sizeof(line), "%llu\r\n", (unsigned long long)microseconds());

    if(size > length - position) size = length - position;

    for(size_t i = 0; i < size; i++) ((char *)buffer)[i] = line[position + i];

    position += size;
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

    set(value);
    return (int64_t)size;
}

/**
 * The control channel: DOS64_IOCTL_READ_CONTROL gives a timer_status, DOS64_IOCTL_WRITE_CONTROL takes a timer_command.
 * The kernel has checked the program's buffer, which the driver reads and writes directly. A structure of another size
 * is not the device's, and the kernel may bring other functions, which the device refuses.
 */
static int64_t timer_ioctl(void *context, unsigned function, void *buffer, size_t size)
{
    (void)context;

    if(function == DOS64_IOCTL_READ_CONTROL)
    {
        if(size < sizeof(timer_status)) return -DOS64_E_INVALID_DATA;

        timer_status *status = buffer;

        status->microseconds = microseconds();
        status->frequency    = rate;
        status->resolution   = rate >= 1000000000 ? 1 : (uint32_t)((1000000000 + rate - 1) / rate);
        status->running      = running;
        status->readers      = readers;
        status->reserved     = 0;
        return sizeof(timer_status);
    }

    if(function != DOS64_IOCTL_WRITE_CONTROL) return -DOS64_E_INVALID_FUNCTION;

    if(size < sizeof(timer_command)) return -DOS64_E_INVALID_DATA;

    const timer_command *command = buffer;

    switch(command->command)
    {
        case TIMER_SET:
            set(command->value);
            break;
        case TIMER_START:
            // It runs on from where it stopped.
            if(!running) set(stopped);
            running = true;
            break;
        case TIMER_STOP:
            if(running) stopped = microseconds();
            running = false;
            break;
        case TIMER_RESET:
            running = true;
            set(0);
            break;
        default:
            return -DOS64_E_INVALID_DATA;
    }

    return sizeof(timer_command);
}

/**
 * The device, with the functions of driver ABI 20, ioctl, open and close: it is added by dos64k_add_char_device_size(),
 * which is given the structure's size, so that the kernel knows they are there.
 */
static const dos64_char_device device = {
    .name  = "TIMER$",
    .read  = timer_read,
    .write = timer_write,
    .ioctl = timer_ioctl,
    .open  = timer_open,
    .close = timer_close,
};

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

    running = true;
    set(0);

    int r = dos64k_add_char_device_size(&device, sizeof(device));

    // Drivers say what they are as they load, unless their command line has /Q.
    if(r == 0 && !quiet)
        dos64k_print("TIMER.SYS: the TIMER$ device, microseconds from a counter of %llu MHz",
                     (unsigned long long)(rate / 1000000));

    return r;
}