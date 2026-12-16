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

int DriverEntry(const dos64_driver_info *info)
{
    dos64k_log("SAMPLE.SYS loaded from %s with \"%s\"", info->path, info->arguments);

    return dos64k_add_char_device(&device);
}