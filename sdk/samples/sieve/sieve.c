// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sieve.c
 * @brief The sieve of Eratosthenes, BYTE magazine's benchmark of 1981, timed with DOS64's microsecond clock.
 *
 * SIEVE [size] [runs] finds the primes below 8191 ten thousand times, or below size, runs times.
 */

#include <stdio.h>
#include <stdlib.h>

#include <dos64.h>

/** Crosses out the multiples of each number not crossed out yet; what is left is prime. Returns how many. */
static unsigned sieve(char *flags, unsigned size)
{
    unsigned count = 0;

    for(unsigned i = 0; i < size; i++) flags[i] = 1;

    for(unsigned i = 2; i < size; i++)
    {
        if(!flags[i]) continue;

        for(unsigned k = i + i; k < size; k += i) flags[k] = 0;

        count++;
    }

    return count;
}

int main(int argc, char **argv)
{
    unsigned size = argc > 1 ? (unsigned)atoi(argv[1]) : 8191, runs = argc > 2 ? (unsigned)atoi(argv[2]) : 10000;
    char    *flags  = malloc(size);
    unsigned primes = 0;

    if(!flags || size < 3 || !runs) return 1;

    // dos64_microseconds() counts from start-up, on the same clock as dos64_ticks()'s milliseconds.
    int64_t started = dos64_microseconds();

    for(unsigned run = 0; run < runs; run++) primes = sieve(flags, size);

    int64_t took = dos64_microseconds() - started;

    printf("%u primes below %u, found %u times in %lld.%06lld seconds\n", primes, size, runs,
           (long long)(took / 1000000), (long long)(took % 1000000));
    printf("%.2f microseconds a sieve, %.0f sieves a second\n", (double)took / runs,
           took ? runs * 1000000.0 / (double)took : 0.0);

    free(flags);

    return 0;
}