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
 * @file nls.h
 * @brief DOS64's country, code page and keyboard layout for DOS programs.
 */

#ifndef DOS64_VDM_NLS_H
#define DOS64_VDM_NLS_H

/** Sets DOSBox's country, code page and keyboard layout to DOS64's, before the program's own settings (patch 0012). */
void VDM_NationalSettings();

/** Answers KEYB's INT 2Fh AH=ADh functions; once DOSBox's DOS is initialised. */
void VDM_KeybStart();

#endif  // DOS64_VDM_NLS_H