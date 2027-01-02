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
 * @file SDL_syspower.c
 * @brief SDL's battery status on DOS64.
 */

#include "SDL_internal.h"

#ifdef SDL_POWER_DOS64

#include <dos64.h>

#include "SDL_power.h"
#include "power/SDL_syspower.h"

SDL_bool SDL_GetPowerInfo_DOS64(SDL_PowerState *state, int *seconds, int *percent)
{
    dos64_power_status status;
    Uint64             remaining = 0, full = 0;
    Uint32             rate = 0;
    SDL_bool           present = SDL_FALSE, charging = SDL_FALSE;
    int                i;

    SDL_zero(status);
    status.size = sizeof(status);

    if (dos64_get_power_status(&status) < 0) {
        return SDL_FALSE;
    }

    for (i = 0; i < status.battery_count && i < DOS64_BATTERIES; i++) {
        const dos64_battery *battery = &status.batteries[i];

        if (!battery->present) {
            continue;
        }

        present = SDL_TRUE;

        if (battery->state & DOS64_BATTERY_CHARGING) {
            charging = SDL_TRUE;
        }

        if (battery->remaining != DOS64_BATTERY_UNKNOWN && battery->full_capacity != DOS64_BATTERY_UNKNOWN) {
            remaining += battery->remaining;
            full += battery->full_capacity;
        }

        if (battery->rate != DOS64_BATTERY_UNKNOWN) {
            rate += battery->rate;
        }
    }

    *percent = full ? (int)SDL_min(remaining * 100 / full, 100) : -1;
    *seconds = -1;

    if (!present) {
        *state = SDL_POWERSTATE_NO_BATTERY;
        *percent = -1;
    } else if (charging) {
        *state = SDL_POWERSTATE_CHARGING;
    } else if (status.ac == 1) {
        *state = SDL_POWERSTATE_CHARGED;
    } else {
        *state = SDL_POWERSTATE_ON_BATTERY;

        if (rate) {
            *seconds = (int)(remaining * 3600 / rate);
        }
    }

    return SDL_TRUE;
}

#endif