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
 * @brief The keyboard and the mouse of the emulated PC are the console's.
 */

#ifndef DOS64_VDM_INPUT_H
#define DOS64_VDM_INPUT_H

#include <cstdint>

/** Takes the console's keyboard in raw mode and its mouse; once DOSBox's modules are initialised. */
void VDM_InputStart();

/**
 * DOS64's mouse speed and acceleration profiles, as CONFIG.SYS's MOUSE= set them, for DOSBox's INT 33h driver to start
 * with (DOSBox patch 0031): the sensitivity across, down and of the double speed threshold, the profiles as INT 33h
 * AX=002Bh lays them out, and the profile in use (D272).
 */
void VDM_MouseSettings(uint16_t sensitivity[3], uint8_t profiles[324], uint16_t *active);

/** Gives the emulated keyboard controller and mouse what happened since the last call. */
void VDM_InputPoll();

/** Gives the keyboard back to the console. */
void VDM_InputStop();

/**
 * Called by DOSBox before it destroys its modules (patch 0015): gives the keys left unread in the BIOS's keyboard
 * buffer back to DOS64's, for the shell, and ends raw mode.
 */
void VDM_ModulesEnding();

#endif  // DOS64_VDM_INPUT_H