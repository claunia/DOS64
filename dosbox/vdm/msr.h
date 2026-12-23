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
 * @file msr.h
 * @brief The memory type range registers DOS programs see in the VDM: a copy of their own, never the CPU's (D365).
 *
 * Programs that speed up video memory, as FASTVID does, read and write the MTRRs with RDMSR and WRMSR to make the
 * VGA window or the linear framebuffer write-combining. The VDM's video memory is the emulated adapter's, so their
 * types change nothing; the VDM keeps a copy that reads back what was written, starting from a plausible set: memory
 * write-back, the VGA window uncacheable, the BIOS areas write-protected, and the linear framebuffer uncacheable.
 * Every other MSR stays out of reach.
 */

#ifndef DOS64_VDM_MSR_H
#define DOS64_VDM_MSR_H

#include <cstdint>

/// IA32_MTRRCAP: 8 variable ranges, the fixed ones, write-combining.
constexpr uint32_t VDM_MSR_MTRRCAP = 0xFE;

/// The first variable range's base; its mask follows, and so on for the 8 pairs up to 20Fh.
constexpr uint32_t VDM_MSR_MTRR_PHYSBASE0 = 0x200;

/// IA32_MTRR_DEF_TYPE: the default type, and the fixed and variable ranges on.
constexpr uint32_t VDM_MSR_MTRR_DEF_TYPE = 0x2FF;

/**
 * Reads MSR @p msr into @p value as the VDM shows it.
 *
 * @return false for an MSR the VDM does not show: the program gets the general protection fault a CPU raises.
 */
bool VDM_ReadMsr(uint32_t msr, uint64_t *value);

/**
 * Writes @p value to MSR @p msr in the VDM's copy.
 *
 * @return false for an MSR the VDM does not show, or a value with bits the CPU keeps reserved, for which a CPU raises a
 *         general protection fault; MTRRCAP is read-only.
 */
bool VDM_WriteMsr(uint32_t msr, uint64_t value);

/** Puts the copy back as the VDM starts with it. */
void VDM_ResetMsrs();

#endif  // DOS64_VDM_MSR_H