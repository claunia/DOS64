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
 * @file joystick.h
 * @brief The emulated PC's game port, fed from DOS64's joysticks and gamepads (D349).
 */

#ifndef DOS64_VDM_JOYSTICK_H
#define DOS64_VDM_JOYSTICK_H

/** Starts feeding the game port; once DOSBox's modules are initialised. */
void VDM_JoystickStart();

/** Gives the game port the first joysticks' axes and buttons as they are now. */
void VDM_JoystickPoll();

/** Stops feeding it. */
void VDM_JoystickStop();

#endif  // DOS64_VDM_JOYSTICK_H