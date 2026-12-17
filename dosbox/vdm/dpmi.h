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
 * @file dpmi.h
 * @brief The VDM's DPMI host: protected-mode DOS programs run natively, their services in the VDM (D099).
 */

#ifndef DOS64_VDM_DPMI_H
#define DOS64_VDM_DPMI_H

#include <cstddef>

/** Offers DPMI to DOS programs through INT 2Fh AX=1687h; once DOSBox's DOS is up. */
void VDM_DpmiStart();

/** True when DOSBox's physical page @p phys_page is DOS64 memory the host shows for its client (DOSBox patch 0018). */
bool VDM_NativePage(size_t phys_page);

#include "config/config.h"

/** Adds the [dpmi] section to DOSBox's configuration, before it is parsed (DOSBox patch 0019). */
void VDM_AddConfigSection(const ConfigPtr &conf);

#endif  // DOS64_VDM_DPMI_H