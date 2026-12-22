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
 * @file showsounds.h
 * @brief ShowSounds, the access aid that shows the sounds: a symbol in the top left corner, or the screen flashing.
 */

#ifndef DOS64_KERNEL_CONSOLE_SHOWSOUNDS_H
#define DOS64_KERNEL_CONSOLE_SHOWSOUNDS_H

#include <stdint.h>

#include "console/access.h"

#define SHOWSOUNDS_OTHER_MS 500  ///< A program's beep this long or longer is shown; shorter ones are not.

/**
 * Shows a sound of @p milliseconds as the settings say: the symbol for @p shown, or a flash. Callable from interrupt
 * handlers; the screen changes in deferred work.
 */
void showsounds_show(access_shown shown, uint32_t milliseconds);

/**
 * A program's beep starts, for @p milliseconds: shown, as another program's sound, once it has sounded
 * SHOWSOUNDS_OTHER_MS, until it ends. A beep cut short or followed by another before then is not shown.
 */
void showsounds_beep(uint32_t milliseconds);

/** The program's beep stopped before its time: its symbol goes, once it has shown for its least time. */
void showsounds_beep_stop(void);

#endif  // DOS64_KERNEL_CONSOLE_SHOWSOUNDS_H