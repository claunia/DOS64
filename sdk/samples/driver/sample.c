// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sample.c
 * @brief A sample DOS64 driver: a character device, SAMPLE$, that reads as a greeting and logs what is written to it.
 *
 * Load it with DEVICE=SAMPLE.SYS [anything] in CONFIG.SYS, or DEVLOAD SAMPLE.SYS [anything]; what follows its name goes
 * to the kernel log.
 */

#include <dos64/driver.h>

static const char greeting[] = "Hello from SAMPLE.SYS\r\n";
static size_t     position;

static int64_t sample_read(void *context, void *buffer, size_t length)
{
    (void)context;

    // The greeting, then the end, then the greeting again for the next reader.
    if(position == sizeof(greeting) - 1)
    {
        position = 0;
        return 0;
    }

    size_t left = sizeof(greeting) - 1 - position;

    if(length > left) length = left;

    for(size_t i = 0; i < length; i++) ((char *)buffer)[i] = greeting[position + i];

    position += length;

    return (int64_t)length;
}

static int64_t sample_write(void *context, const void *buffer, size_t length)
{
    (void)context;

    dos64k_log("SAMPLE$ got %u bytes: %.*s", (unsigned)length, (int)length, (const char *)buffer);

    return (int64_t)length;
}

static const dos64_char_device device = {"SAMPLE$", NULL, sample_read, sample_write, NULL};

/** Reads the command line: /Q sets *quiet. False for anything else. */
static bool read_switches(const char *arguments, bool *quiet)
{
    for(const char *s = arguments ? arguments : ""; *s;)
    {
        if(*s == ' ' || *s == '\t')
        {
            s++;
            continue;
        }

        // /Q or -Q, as a whole word, is the only switch it takes.
        if((*s != '/' && *s != '-') || (s[1] | 0x20) != 'q' ||
           (s[2] != 0 && s[2] != ' ' && s[2] != '\t' && s[2] != '/'))
            return false;

        *quiet = true;
        s += 2;
    }

    return true;
}

int DriverEntry(const dos64_driver_info *info)
{
    bool quiet = false;

    // A command line it does not take: it does not load, and says nothing, as DOS64 tells the user.
    if(!read_switches(info->arguments, &quiet)) return -DOS64_E_INVALID_PARAMETER;

    int r = dos64k_add_char_device(&device);

    // Drivers say what they are as they load, unless their command line has /Q.
    if(r == 0 && !quiet) dos64k_print("SAMPLE.SYS: the SAMPLE$ device, from %s", info->path);

    return r;
}