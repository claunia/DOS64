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
 * @file memory.h
 * @brief What DOS programs get in the VDM, measured for DOS64's MEM (D110).
 */

#ifndef DOS64_VDM_MEMORY_H
#define DOS64_VDM_MEMORY_H

#include <string>

/** The program MEM has the VDM run to measure its memory. */
constexpr const char *VdmMemoryProgram = "Z:\\VDMMEM.COM";

/** When @p program is VdmMemoryProgram, puts it on Z: for the autoexec to run. Returns whether it is. */
bool VDM_MemoryProgram(const std::string &program);

#endif  // DOS64_VDM_MEMORY_H