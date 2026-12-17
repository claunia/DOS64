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
 * @file video.h
 * @brief Graphics modes of the emulated adapter drawn on the display.
 */

#ifndef DOS64_VDM_VIDEO_H
#define DOS64_VDM_VIDEO_H

/** Whether the display shows the emulated adapter's graphics rather than the console's text. */
bool VDM_VideoShowing();

/** Gives the display back to the console, which the caller then sets to a text mode. */
void VDM_VideoLeave();

#endif  // DOS64_VDM_VIDEO_H