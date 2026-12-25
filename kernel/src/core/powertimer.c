// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file powertimer.c
 * @brief The power timers (D406): when the disks stand by, the monitor is blanked, the computer sleeps and it switches
 * off.
 */

#include "core/powertimer.h"

void power_timer_init(power_timer_state *state, uint64_t now)
{ *state = (power_timer_state){.set = now, .input = now, .active = now}; }

void power_timer_set(power_timer_state *state, const power_timer_settings *settings, uint64_t now)
{
    state->settings = *settings;
    state->set      = now;
}

bool power_timer_input(power_timer_state *state, uint64_t now)
{
    bool was = state->blank;

    state->input  = now;
    state->active = now;
    state->blank  = false;
    return was;
}

void power_timer_transfer(power_timer_state *state, uint64_t now) { state->active = now; }

/** Whether @p seconds have passed since @p since, or since the settings changed when that was later. */
static bool passed(const power_timer_state *state, uint32_t seconds, uint64_t since, uint64_t now)
{
    if(!seconds) return false;

    if(state->set > since) since = state->set;

    return now >= since && now - since >= (uint64_t)seconds * 1000;
}

unsigned power_timer_due(power_timer_state *state, uint64_t now)
{
    unsigned due = 0;

    if(!state->blank && passed(state, state->settings.monitor, state->input, now))
    {
        state->blank = true;
        due |= POWER_TIMER_BLANK;
    }

    if(passed(state, state->settings.off, state->active, now))
        due |= POWER_TIMER_OFF;
    else if(passed(state, state->settings.sleep, state->active, now))
        due |= POWER_TIMER_SLEEP;

    return due;
}

bool power_timer_disk_due(const power_timer_state *state, uint64_t last, uint64_t now)
{ return passed(state, state->settings.disk, last, now); }

uint32_t power_timer_idle(const power_timer_state *state, uint64_t now)
{
    uint64_t seconds = now > state->input ? (now - state->input) / 1000 : 0;

    return seconds > UINT32_MAX ? UINT32_MAX : (uint32_t)seconds;
}