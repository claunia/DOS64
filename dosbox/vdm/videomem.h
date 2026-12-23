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
 * @file videomem.h
 * @brief The emulated adapter's video memory, shown where a native DPMI client draws (D375).
 */

#ifndef DOS64_VDM_VIDEOMEM_H
#define DOS64_VDM_VIDEOMEM_H

#include <cstddef>
#include <cstdint>

/** The adapter's video memory, @p bytes of DOS64 memory of its own, zeroed (DOSBox patch 0037). */
void *VDM_VideoMemoryAllocate(size_t bytes);

/** DOSBox changed how the video memory is reached, a mode, a bank or the framebuffer: the aliases go. */
void VDM_VideoMemoryChanged();

/**
 * A native DPMI client's access to linear address @p address, in the VGA window or the linear framebuffer, faulted:
 * shows the plain memory there. False when it is not plain memory, and the emulated CPU is to carry the access out.
 */
bool VDM_VideoShow(uint32_t address);

/** Removes every alias, as a client ends. */
void VDM_VideoHide();

/**
 * From now on, counts the emulated CPU's accesses to the VGA window's pages that are not plain memory, which their own
 * page handlers still carry out (D382), the ones DOSBox puts in place meanwhile included. Calls nest.
 */
void VDM_VideoCountStart();

/** Ends what the matching VDM_VideoCountStart() began: the last puts the VGA window's own page handlers back. */
void VDM_VideoCountStop();

/** The accesses counted so far, which only ever grow. */
uint64_t VDM_VideoAccesses();

#endif  // DOS64_VDM_VIDEOMEM_H