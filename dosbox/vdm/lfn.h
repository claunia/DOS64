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
 * @file lfn.h
 * @brief Long file names for DOS programs: INT 21h AX=71xxh.
 */

#ifndef DOS64_VDM_LFN_H
#define DOS64_VDM_LFN_H

/** Carries out the INT 21h AH=71h function in the emulated CPU's registers (DOSBox patch 0011). */
void VDM_LongNameFunction();

#endif  // DOS64_VDM_LFN_H