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
 * @file text.h
 * @brief A text-mode DOS program shares the console's screen (D086).
 */

#ifndef DOS64_VDM_TEXT_H
#define DOS64_VDM_TEXT_H

/** Gives the emulated adapter the console's text mode, cells and cursor; once its modules are initialised. */
void VDM_TextStart();

/** Brings the console up to the emulated text screen: at most every few frames, or @p now. */
void VDM_TextSync(bool now);

/** Gives the console its text back, in its own look, when the program ended in a graphics mode or changed its look. */
void VDM_TextStop();

#endif  // DOS64_VDM_TEXT_H