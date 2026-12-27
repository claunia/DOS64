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
 * @file input.h
 * @brief SAPPHIRE's host backend for input: polls the keyboard and mouse through DOS64's calls.
 */

#ifndef SAPPHIRE_HOST_INPUT_H
#define SAPPHIRE_HOST_INPUT_H

#include "host.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** Polls the keyboard and mouse for up to @p milliseconds, routing each event to the program it is for
     *  (D253). Returns when an event is queued for @p p or the time is up. */
    void host_input_poll(host_program *p, unsigned milliseconds);

    /** Puts the keyboard in key event mode (D252) and empties the type-ahead buffer, so a Ctrl+C reaches the
     *  programs as a key instead of ending the session (D411). Called once at start-up and after each DOS
     *  program run at the command line. */
    void host_input_keys(void);

#ifdef __cplusplus
}
#endif

#endif  // SAPPHIRE_HOST_INPUT_H
