// SPDX-License-Identifier: Zlib
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * This software is provided 'as-is', without any express or implied warranty. In no event will the authors be held
 * liable for any damages arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose, including commercial applications, and to
 * alter it and redistribute it freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not claim that you wrote the original software.
 *    If you use this software in a product, an acknowledgment in the product documentation would be appreciated but is
 *    not required.
 * 2. Altered source versions must be plainly marked as such, and must not be misrepresented as being the original
 *    software.
 * 3. This notice may not be removed or altered from any source distribution.
 */
/**
 * @file SDL_systimer.c
 * @brief SDL's clock on DOS64.
 */

#include "SDL_internal.h"

#ifdef SDL_TIMER_DOS64

#include <threads.h>
#include <time.h>

#include <dos64.h>

#include "SDL_timer.h"

static SDL_bool ticks_started = SDL_FALSE;
static Uint64   ticks_start   = 0;  // Microseconds since DOS64 started.

void SDL_TicksInit(void)
{
    if (!ticks_started) {
        ticks_started = SDL_TRUE;
        ticks_start   = (Uint64)dos64_microseconds();
    }
}

void SDL_TicksQuit(void)
{
    ticks_started = SDL_FALSE;
}

Uint64 SDL_GetTicks64(void)
{
    if (!ticks_started) {
        SDL_TicksInit();
    }

    return ((Uint64)dos64_microseconds() - ticks_start) / 1000;
}

Uint64 SDL_GetPerformanceCounter(void)
{
    return (Uint64)dos64_microseconds();
}

Uint64 SDL_GetPerformanceFrequency(void)
{
    return 1000000;
}

void SDL_Delay(Uint32 ms)
{
    if (ms == 0) {
        thrd_yield();
    } else {
        struct timespec time;

        time.tv_sec  = ms / 1000;
        time.tv_nsec = (long)(ms % 1000) * 1000000;
        thrd_sleep(&time, NULL);  // Lets the other threads run, as dos64_sleep() would not.
    }
}

#endif