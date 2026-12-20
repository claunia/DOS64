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
 * @file redirect.h
 * @brief DOS's network redirector functions for DOS programs, through DOS64's NET calls (D266).
 */

#ifndef DOS64_VDM_REDIRECT_H
#define DOS64_VDM_REDIRECT_H

/**
 * INT 21h AX=5D07h to 5D09h, 5E02h to 5E05h and 5F02h to 5F04h, in the emulated CPU's registers: true when it was
 * one of them, done, false for DOSBox's own (DOSBox patch 0029).
 */
bool VDM_NetworkFunction();

#endif  // DOS64_VDM_REDIRECT_H