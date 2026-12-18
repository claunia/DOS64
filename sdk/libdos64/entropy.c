// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file entropy.c
 * @brief What mbedTLS asks of DOS64: its hardware entropy source, the processor's RDSEED, else RDRAND, and its
 * millisecond clock.
 *
 * The SDK's mbedTLS is built with MBEDTLS_ENTROPY_HARDWARE_ALT, and DOS64 has no operating system source of randomness
 * for it to read: this is its only source. RDSEED gives conditioned entropy straight from the processor's source, and
 * is preferred; RDRAND, from its generator, is what older processors have. A processor with neither gives no entropy,
 * and mbedTLS then fails to seed, as it must, rather than use something guessable.
 */

#include <stddef.h>
#include <stdint.h>

#include <cpuid.h>

#include <dos64/dos64.h>

/** mbedTLS's clock for TLS's timeouts and session ages (MBEDTLS_PLATFORM_MS_TIME_ALT): milliseconds since start-up. */
int64_t mbedtls_ms_time(void) { return dos64_ticks(); }

/** 1 RDSEED, 2 RDRAND, 3 neither; 0 not asked yet. */
static int source;

static int find_source(void)
{
    unsigned a, b, c, d;

    if(__get_cpuid_count(7, 0, &a, &b, &c, &d) && (b & bit_RDSEED)) return 1;

    if(__get_cpuid(1, &a, &b, &c, &d) && (c & bit_RDRND)) return 2;

    return 3;
}

/** One 64-bit value from the source, retried as Intel advises when it is momentarily empty: false when it stays so. */
static int draw(uint64_t *value)
{
    for(int tries = 0; tries < 100; tries++)
    {
        unsigned char ok;

        if(source == 1)
            __asm__ volatile("rdseed %0; setc %1" : "=r"(*value), "=qm"(ok));
        else
            __asm__ volatile("rdrand %0; setc %1" : "=r"(*value), "=qm"(ok));

        if(ok) return 1;

        __asm__ volatile("pause");
    }

    return 0;
}

int mbedtls_hardware_poll(void *data, unsigned char *output, size_t length, size_t *written)
{
    (void)data;

    *written = 0;

    if(!source) source = find_source();

    if(source == 3) return -1;

    while(*written < length)
    {
        uint64_t value;

        if(!draw(&value)) break;

        for(int i = 0; i < 8 && *written < length; i++) output[(*written)++] = (unsigned char)(value >> (8 * i));
    }

    return 0;
}